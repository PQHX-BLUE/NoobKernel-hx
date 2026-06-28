# Phase 1 内核进程管理与 IPC 修补实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 将当前工作树修补为 Phase 1 完成状态——进程管理、IPC、信号递送、COW fork、futex、线程支持全部正常编译运行。

**Architecture:** 基于完整审计的 22 项检查结果，按依赖关系排序 11 个独立任务。每个任务独立可测试（`make clean && make -j$(nproc)`），修复累积后内核可在 QEMU 中启动并通过所有的 musl、glibc 测试，测试以“=== Done ===”结束。

**Tech Stack:** RISC-V 64 (rv64imafdc), GCC 10.2, QEMU 6.x+, Sv39 页表, Linux 5.10 syscall ABI

## 审计摘要

| # | 检查项 | 状态 |
|---|--------|------|
| 1 | signal.c 编译进 Makefile | ❌ 缺失 |
| 2 | futex.c 编译进 Makefile | ❌ 缺失 |
| 3 | usertrapret 调用 check_and_deliver_signal | ❌ 缺失 |
| 4 | IllegalInstruction panic → SIGILL | ❌ panic |
| 5 | Load/StorePageFault 调 do_page_fault | ❌ panic |
| 6 | do_page_fault 函数存在 | ❌ 缺失 |
| 7 | uvmcopy 使用 COW | ❌ 全拷贝 |
| 8 | page->refs 在 buddy 中使用 | ❌ 字段存在但未使用 |
| 9 | reparent_to_init 存在 | ❌ 缺失 |
| 10 | sys_wait4 调用 free_proc 回收僵尸 | ❌ 缺失 |
| 11 | SYS_futex / SYS_exit_group 分发 | ❌ 缺失 |
| 12 | getpid 返回 tgid | ❌ 返回 pid |
| 13 | clone dentry 泄露 | ❌ 泄露 |
| 15 | pipe O_NONBLOCK | ❌ 缺失 |
| 16 | sleep() 竞态 | ❌ 先释放锁再设状态 |
| 18 | handle_timer 扫描 proc_list | ❌ 缺失 |
| 19 | sys_set_tid_address 实现 | ❌ stub |

## Global Constraints

- `make clean && make -j$(nproc)` 零警告编译成功
- 内核在 `./start_qemu.sh 120` 下启动不 panic
- 前 8 个 musl 测试（brk→uname）稳定通过
- 遵循已有代码风格（Linux 内核命名、4 空格缩进、中文注释）
- 所有 proc/task 结构体字段保持现有布局不变，只添加新字段不得重排已有字段
- 不使用 git 历史，仅根据 phase1.md 描述添加缺失功能

---

### Task 1: 构建修复 — 将 signal.c 和 futex.c 编译进内核

**Files:**
- Modify: `src/task/Makefile:2`
- Modify: `src/syscall/Makefile:4`

**Interfaces:**
- Consumes: 已存在于 `src/task/signal.c` 的 `check_and_deliver_signal()` 函数
- Consumes: 已存在于 `src/syscall/futex.c` 的 `sys_futex()` 函数
- Produces: `signal.o` 和 `futex.o` 被链接进内核（函数符号可用，待后续 task 调用）

- [ ] **Step 1: 将 signal.c 加入 task/Makefile 编译列表**

文件 `src/task/Makefile`，将第 2 行：
```makefile
SRCS := switch.S idle.S proc.c sched.c kthread_entry.S kthread.c
```
改为：
```makefile
SRCS := switch.S idle.S proc.c sched.c kthread_entry.S kthread.c signal.c
```

- [ ] **Step 2: 将 futex.c 加入 syscall/Makefile 编译列表**

文件 `src/syscall/Makefile`，将第 4 行：
```makefile
SRCS := syscall.c uspace.c file.c proc.c ipc.c mmap.c
```
改为：
```makefile
SRCS := syscall.c uspace.c file.c proc.c ipc.c mmap.c futex.c
```

- [ ] **Step 3: 编译验证**

```bash
make clean && make -j$(nproc)
```
Expected: 编译成功，无未定义引用错误（`check_and_deliver_signal` 和 `sys_futex` 符号存在）。

- [ ] **Step 4: Commit**

```bash
git add src/task/Makefile src/syscall/Makefile
git commit -m "fix(build): compile signal.c and futex.c into kernel"
```

---

### Task 2: 修复 sleep() 唤醒竞态 — 先设状态再释放锁

**Files:**
- Modify: `src/task/sched.c:94-118`

**Interfaces:**
- Consumes: `struct proc->state`, `struct proc->chan`, `spinlock_t`
- Produces: `sleep()` 在释放锁前设置 `PROC_SLEEPING`，关闭 `wakeup()` 的丢失唤醒窗口

- [ ] **Step 1: 修改 sleep() 函数——先设状态再释放锁**

文件 `src/task/sched.c`，将 `sleep()` 函数（第 94-118 行）替换为：

```c
void sleep(void *chan, spinlock_t *lock)
{
	struct proc *p = thiscpu()->proc;
	if (!p)
		panic("sleep: no current proc");

	// errorf("sleep: pid=%d on chan=%p state=%d", p->pid, chan, p->state);

	/* Must set chan and state BEFORE releasing the lock to close
	 * the lost-wakeup window: if wakeup() runs concurrently and
	 * sees PROC_SLEEPING + matching chan, it will enqueue us. */
	p->chan = chan;
	p->state = PROC_SLEEPING;

	if (lock) {
		spinlock_release(lock);
	}

	// errorf("sleep: pid=%d chan=%p → SLEEPING, yielding", p->pid, chan);
	sched_yield();

	// errorf("sleep: pid=%d WOKE UP state=%d", p->pid, p->state);

	p->chan = NULL;

	if (lock) {
		spinlock_acquire(lock);
	}
}
```

- [ ] **Step 2: 编译验证**

```bash
make clean && make -j$(nproc)
```
Expected: 编译成功。

- [ ] **Step 3: 逻辑自检**

确认 `sched_yield()` 中的 switch 对 `PROC_SLEEPING` 的处理：
```bash
grep -A 15 "^void sched_yield" src/task/sched.c
```
预期结果：`PROC_SLEEPING` 落入 `default: break`（不入队），只在 `wakeup()` 通过 `proc_list_lock` 保护将 `PROC_SLEEPING` → `PROC_RUNNABLE` 后 `enqueue_proc`。

- [ ] **Step 4: Commit**

```bash
git add src/task/sched.c
git commit -m "fix(sched): set PROC_SLEEPING before releasing lock in sleep()"
```

---

### Task 3: 实现 do_page_fault() 替换 usertrap panic

**Files:**
- Modify: `src/mm/vm.c`（在 va2pa 之后添加新函数）
- Modify: `src/trap/trap.c:156-203`（替换 LoadPageFault/StorePageFault/InstructionPageFault case）
- Modify: `include/mm/vm.h:19`（添加函数声明）
- Potentially Modify: `include/mm/vma.h` 和 `src/mm/vma.c`（如果 vma_lookup 缺失）

**Interfaces:**
- Consumes: `va2pte()` (from pagetable.h), `kzalloc_page()` (from kalloc.h), `PTE_FLAGS()`, `PTE2PA()`, `PA2PTE()`, `mappages()` (from pagetable.h), 全局 `kpagetable`
- Consumes: `struct proc->pagetable`, `struct proc->vma`, `struct proc->sig_pending`, `struct vma` (from vma.h)
- Consumes: `SIGILL`/`SIGSEGV` 定义 (from signal.h)
- Produces: `int do_page_fault(struct proc *p, uintptr_t faddr, int cause)` — 返回 0 成功，<0 应递送信号
- Produces: `handle_page_fault()` 从 `usertrap()` 调用，替代 panic

- [ ] **Step 1: 确认 vma_lookup 是否存在**

```bash
grep -rn "vma_lookup" include/mm/vma.h src/mm/vma.c 2>/dev/null
```

如果缺失，在 `include/mm/vma.h` 的文件末尾添加声明：
```c
struct vma *vma_lookup(struct proc *p, uintptr_t addr);
```

在 `src/mm/vma.c` 中添加实现：
```c
struct vma *vma_lookup(struct proc *p, uintptr_t addr)
{
	struct list_head *pos;
	list_for_each(pos, &p->vma) {
		struct vma *v = list_entry(pos, struct vma, list);
		if (addr >= v->start && addr < v->start + v->length)
			return v;
	}
	return NULL;
}
```

- [ ] **Step 2: 在 include/mm/vm.h 添加函数声明**

文件 `include/mm/vm.h`，在第 19 行（`extern pagetable_t kpagetable;` 之后）添加：

```c
int do_page_fault(struct proc *p, uintptr_t faddr, int cause);
```

- [ ] **Step 3: 在 src/mm/vm.c 添加 includes 和实现 do_page_fault()**

文件 `src/mm/vm.c`，在现有 `#include <mm/kalloc.h>` 之后添加缺失的 includes：

```c
#include <task/proc.h>
#include <mm/vma.h>
#include <ipc/signal.h>
#include <misc/string.h>
```

在 `va2pa()` 函数之后（第 25 行之后）添加 `do_page_fault()` 实现：

```c
/*
 * do_page_fault — handle user-space page faults.
 *
 * cause: LoadPageFault (13), StorePageFault (15), or InstructionPageFault (12)
 *
 * Logic:
 *  1. Look up VMA covering faddr — if none, check stack growth; else SIGSEGV
 *  2. Check VMA permissions against access type: Store→!W=SIGSEGV, Exec→!X=SIGILL
 *  3. COW: if PTE exists with M flag but no W, and VMA is writable
 *     (refs=1 → re-enable W; refs>1 → copy page, remap RW)
 *  4. Demand paging: if no PTE or no M flag, allocate zero page, map RW
 */
int do_page_fault(struct proc *p, uintptr_t faddr, int cause)
{
	uintptr_t va = PAGE_ALIGN_DOWN(faddr);
	pte_t *pte;
	struct vma *vma;

	if (!p || !p->pagetable)
		return -1;

	/* ── 1. Find the VMA covering this address ── */
	vma = vma_lookup(p, va);

	/* ── 2. Check permissions ── */
	if (!vma) {
		/* No VMA: check if it's a stack growth page */
		uintptr_t sp = p->tf ? p->tf->sp : USER_TOP;
		if (va >= PAGE_ALIGN_DOWN(sp - PAGE_SIZE) && va < USER_TOP) {
			/* auto-grow stack */
			goto alloc_page;
		}
		p->sig_pending |= (1ULL << SIGSEGV);
		errorf("do_page_fault: no VMA for va=%p pid=%d", va, p->pid);
		return -1;
	}

	if (cause == StorePageFault && !(vma->prot & PTE_W)) {
		p->sig_pending |= (1ULL << SIGSEGV);
		errorf("do_page_fault: write to non-writable VMA va=%p", va);
		return -1;
	}

	if (cause == InstructionPageFault && !(vma->prot & PTE_X)) {
		p->sig_pending |= (1ULL << SIGILL);
		errorf("do_page_fault: exec on non-executable VMA va=%p", va);
		return -1;
	}

	/* ── 3. Look up the existing PTE ── */
	pte = va2pte(p->pagetable, va, false);

	if (pte && (*pte & PTE_M)) {
		/*
		 * PTE exists with M flag.
		 * StorePageFault on a mapped page with !W: COW candidate.
		 */
		if (cause == StorePageFault && !(*pte & PTE_W)) {
			uintptr_t old_pa = PTE2PA(*pte);
			struct page *pg = addr2page((void *)old_pa);

			/* Fast path: only owner, just re-enable W */
			if (pg->refs == 1) {
				*pte |= PTE_W;
				sfence_vma();
				return 0;
			}

			/* Slow path: allocate new page, copy, decrement old refs */
			void *new_page = kzalloc_page();
			if (!new_page) {
				p->sig_pending |= (1ULL << SIGSEGV);
				return -1;
			}
			memcpy(new_page, (void *)old_pa, PAGE_SIZE);
			pg->refs--;
			*pte = PA2PTE((uintptr_t)new_page)
			      | (PTE_FLAGS(*pte) | PTE_W | PTE_M);
			sfence_vma();
			return 0;
		}
		/* LoadPageFault on present PTE: shouldn't happen, but tolerate */
		return 0;
	}

alloc_page:
	/* ── 4. Demand-paging: allocate and map a zero page ── */
	{
		void *page = kzalloc_page();
		if (!page) {
			p->sig_pending |= (1ULL << SIGSEGV);
			return -1;
		}
		int perm = PTE_R | PTE_U | PTE_V | PTE_M;
		if (!vma || (vma->prot & PTE_W))
			perm |= PTE_W;
		if (vma && (vma->prot & PTE_X))
			perm |= PTE_X;
		if (mappages(p->pagetable, va, (uintptr_t)page, 1, perm)) {
			kfree_page(page);
			p->sig_pending |= (1ULL << SIGSEGV);
			return -1;
		}
		return 0;
	}
}
```

- [ ] **Step 4: 在 src/trap/trap.c 用 do_page_fault 替换 panic**

文件 `src/trap/trap.c` 顶部，在 `#include <mm/vm.h>` 之后添加：
```c
#include <mm/vma.h>
```

将第 165-196 行的异常处理段：

```c
		case IllegalInstruction:
			panic("user illegal instruction at %p", p->tf->epc);
		case LoadPageFault:
		case StorePageFault: {
			uintptr_t faddr = arch_fault_addr_read();
			/* try to read PTE at fault address from kernel side */
			pte_t *pte = va2pte(p->pagetable, faddr, false);
			if (pte && (*pte & PTE_V)) {
				panic(...)
			} else if (pte) {
				panic(...)
			} else {
				panic(...)
			}
		}
		case InstructionPageFault:
			panic("user instruction page fault at %p", p->tf->epc);
```

替换为：

```c
		case IllegalInstruction:
			/* Send SIGILL signal instead of panicking */
			errorf("usertrap: user illegal instruction pid=%d at %p",
			       p->pid, p->tf->epc);
			p->sig_pending |= (1ULL << SIGILL);
			usertrapret();
			return;
		case LoadPageFault:
		case StorePageFault:
		case InstructionPageFault: {
			uintptr_t faddr = arch_fault_addr_read();
			if (do_page_fault(p, faddr, cause) < 0) {
				/* signal already set by do_page_fault */
				usertrapret();
				return;
			}
			break;
		}
```

- [ ] **Step 5: 编译验证**

```bash
make clean && make -j$(nproc)
```
Expected: 编译成功，无未定义函数。

- [ ] **Step 6: Commit**

```bash
git add src/mm/vm.c include/mm/vm.h src/trap/trap.c
# 如果修改了 vma.h/vma.c:
git add include/mm/vma.h src/mm/vma.c
git commit -m "feat(mm): implement do_page_fault to replace user page fault panics"
```

---

### Task 4: 信号递送 — 在 usertrapret 中调用 check_and_deliver_signal

**Files:**
- Modify: `src/trap/trap.c:227-236`（usertrapret 函数开头处）

**Interfaces:**
- Consumes: `check_and_deliver_signal()` (from task/signal.c), `struct proc->sig_pending`, `struct proc->saved_tf`
- Produces: `usertrapret()` 在返回到用户态前检查并递送 pending 信号

- [ ] **Step 1: 在 trap.c 添加 extern 声明**

文件 `src/trap/trap.c`，在现有 include 区域末尾添加：

```c
extern void check_and_deliver_signal(struct proc *p);
```

- [ ] **Step 2: 在 usertrapret 开头调用 check_and_deliver_signal**

文件 `src/trap/trap.c`，在 `usertrapret()` 函数中第 235 行（`panic("usertrapret: no current user process");` 闭合括号后）和第 237 行（`/* Stack overflow guard check`）之间添加：

```c
	/* Check and deliver pending signals before returning to userspace */
	check_and_deliver_signal(p);
```

修改后的 usertrapret 开头（第 227-246 行）：

```c
void usertrapret(void)
{
	struct proc *p = thiscpu()->proc;
	uintptr_t trampoline_userret;
	void (*userret_fn)(uintptr_t, u64);

	if (!p || !p->tf)
		panic("usertrapret: no current user process");

	/* Check and deliver pending signals before returning to userspace */
	check_and_deliver_signal(p);

	/* Stack overflow guard check: magic at kstack bottom */
	if (p->kstack) {
		u32 *guard = (u32 *)p->kstack;
		if (guard[0] != 0xDEADBEEF || guard[1] != 0xDEADBEEF)
			panic("KSTACK OVERFLOW pid=%d comm=%s "
			      "magic=%x %x", p->pid, p->comm,
			      guard[0], guard[1]);
	}
	...
```

- [ ] **Step 3: 编译验证**

```bash
make clean && make -j$(nproc)
```
Expected: 编译成功。

- [ ] **Step 4: Commit**

```bash
git add src/trap/trap.c
git commit -m "feat(signal): deliver pending signals in usertrapret"
```

---

### Task 5: COW Fork — page->refs 计数 + uvmcopy 写时复制

**Files:**
- Modify: `src/mm/buddy.c`（buddy_alloc 初始化 refs=1，buddy_free 递减 refs）
- Modify: `src/mm/pagetable.c:117-118`（unmappages 检查 refs 后才释放）
- Modify: `src/syscall/proc.c:55-78`（uvmcopy 改为 COW 共享只读页）
- Modify: `src/mm/vm.c`（do_page_fault COW 分支 —— 已在 Task 3 中包含 refs==1 快速路径）

**Interfaces:**
- Consumes: `struct page` (来自 pm.h)，`page->refs` 字段，`addr2page()`，`PTE_W`，`PTE_FLAGS`
- Produces: `buddy_alloc()` 返回 `refs=1` 的页；`buddy_free()` 检查和递减 refs
- Produces: `unmappages()` 在 `refs>1` 时仅递减 refs，不释放
- Produces: `uvmcopy()` 共享只读页并递增 refs，COW 断点在 do_page_fault 中处理

- [ ] **Step 1: buddy_alloc 初始化 page->refs = 1**

文件 `src/mm/buddy.c`。在 `buddy_alloc` 函数中，找到设置 `page->flags = PM_BUDDY` 的位置（在 buddy_alloc 函数的分配成功路径中），在 flags 设置后添加：

```c
	page->refs = 1;
```

需要在 buddy.c 中找到 buddy_alloc 函数中分配成功的位置。在 `src/mm/buddy.c` 中用 grep 定位：
```bash
grep -n "PM_BUDDY\|buddy_alloc" src/mm/buddy.c | head -20
```

在找到的 flags 赋值处添加 `page->refs = 1;`。

- [ ] **Step 2: buddy_free 递减 refs，refs>1 时仅递减不释放**

文件 `src/mm/buddy.c`，在 `buddy_free` 函数中，在通过 `addr2page(addr)` 获取 `struct page` 后，在调用合并逻辑之前添加：

```c
	struct page *page = addr2page(addr);
	/* COW refcounting: if still shared, just decrement */
	if (page->refs > 1) {
		page->refs--;
		return;
	}
	page->refs = 0;
```

注意：buddy_free 内部可能有 `spinlock_acquire` 需要在此检查之前或之后执行。将 refs 检查放在获取锁之前（如果不需要锁来读 refs），或放在锁内但合并逻辑之前。

定位 buddy_free 函数并用 Edit 修改：找到函数中 `struct page *page = addr2page(addr);` 行之后的第一处代码，在获取 buddy lock 之前插入 refs 递减逻辑。

- [ ] **Step 3: unmappages 检查 refs 后才释放物理页**

文件 `src/mm/pagetable.c`，修改 `unmappages()` 中第 117-118 行的释放逻辑：

原始：
```c
			if(*pte & PTE_M){
				kfree_page((void *)PTE2PA(*pte));
				*pte = 0;
			}
```

改为：
```c
			if (*pte & PTE_M) {
				void *leaf = (void *)PTE2PA(*pte);
				struct page *pg = addr2page(leaf);
				if (pg->refs > 1) {
					pg->refs--;
				} else {
					kfree_page(leaf);
				}
				*pte = 0;
			}
```

需要在 `pagetable.c` 顶部确保 include 了 `#include <mm/pm.h>`。检查：
```bash
grep -n "include.*pm.h" src/mm/pagetable.c
```
如果没有，在 include 区域添加 `#include <mm/pm.h>`。

- [ ] **Step 4: 将 uvmcopy 改为 COW 语义**

文件 `src/syscall/proc.c`，替换 `uvmcopy()` 函数（第 55-78 行）：

原始函数进行全深拷贝（kzalloc_page + memcpy），替换为：
```c
static int uvmcopy(pagetable_t old, pagetable_t new, uintptr_t start,
		   uintptr_t end)
{
	for (uintptr_t va = start; va < end; va += PAGE_SIZE) {
		pte_t *pte = va2pte(old, va, false);
		if (!pte || !(*pte & PTE_M))
			continue;

		uintptr_t pa = PTE2PA(*pte);
		int perm = PTE_FLAGS(*pte) & ~PTE_M;

		/* COW: if page is writable, make it read-only in both
		 * parent and child. Increment page->refs to track sharing. */
		if (perm & PTE_W) {
			perm &= ~PTE_W;           /* child gets read-only */
			*pte &= ~((u64)PTE_W);    /* parent also read-only */
			struct page *pg = addr2page((void *)pa);
			pg->refs++;
		} else {
			struct page *pg = addr2page((void *)pa);
			pg->refs++;
		}

		/* Map same physical page in child (read-only) */
		if (mappages(new, va, pa, 1, perm | PTE_M | PTE_V)) {
			struct page *pg = addr2page((void *)pa);
			pg->refs--;
			return -ENOMEM;
		}
	}
	return 0;
}
```

- [ ] **Step 5: 确认 do_page_fault 中 COW refs==1 快速路径已包含（Task 3 已包含）**

Task 3 的 do_page_fault 实现已包含 refs==1 快速路径。验证：
```bash
grep -n "refs == 1" src/mm/vm.c
```
应该能找到这一行。如果没有（Task 3 尚未实现），在 Task 3 中确认实现。

- [ ] **Step 6: 编译验证**

```bash
make clean && make -j$(nproc)
```
Expected: 编译成功。

- [ ] **Step 7: Commit**

```bash
git add src/mm/buddy.c src/mm/pagetable.c src/syscall/proc.c
git commit -m "feat(fork): implement COW fork with page->refs reference counting"
```

---

### Task 6: 孤儿进程重挂 — reparent_to_init

**Files:**
- Modify: `src/task/proc.c`（在 free_proc 函数附近添加新函数）
- Modify: `include/task/proc.h:175`（添加函数声明）
- Modify: `src/task/kthread.c:72-106`（kthread_exit 调用 reparent）

**Interfaces:**
- Consumes: `proc_list`, `proc_list_lock`, `list_add_tail`/`list_del`/`list_for_each_safe`
- Consumes: pid=1 为 idle（struct cpu->idle），pid=2 为 init（init_user_process 创建）
- Produces: `void reparent_to_init(struct proc *p)` — 退出进程的孤儿重挂到 init
- Produces: `kthread_exit()` 在退出前调用 `reparent_to_init()`

- [ ] **Step 1: 在 proc.c 添加 reparent_to_init() 函数**

文件 `src/task/proc.c`，在 `free_proc()` 函数的闭合 `}`（第 152 行）之后、文件末尾之前添加：

```c
/*
 * reparent_to_init — 将即将退出进程的子进程重新挂到 init(pid=2) 下。
 *
 * 遍历 proc_list 找到 init 进程，将所有子进程从 p 迁移到 init。
 * 这防止孤儿子进程在父进程先退出后成为 dangling 引用。
 */
void reparent_to_init(struct proc *p)
{
	struct proc *init = NULL;
	struct list_head *pos;

	/* 找到 init 进程 (pid=2) */
	spinlock_acquire(&proc_list_lock);
	list_for_each(pos, &proc_list) {
		struct proc *c = list_entry(pos, struct proc, proc_list);
		if (c->pid == 2) {
			init = c;
			break;
		}
	}
	spinlock_release(&proc_list_lock);

	if (!init || init == p) {
		/* 没有 init 或自己就是 init —— 孤儿子进程保持原状 */
		return;
	}

	/* 将所有子进程迁移到 init */
	spinlock_acquire(&p->lock);
	struct list_head *child_pos, *n;
	list_for_each_safe(child_pos, n, &p->children) {
		struct proc *child = list_entry(child_pos, struct proc, sibling);
		list_del(&child->sibling);
		child->parent = init;
		spinlock_acquire(&init->lock);
		list_add_tail(&child->sibling, &init->children);
		spinlock_release(&init->lock);
	}
	INIT_LIST_HEAD(&p->children);
	spinlock_release(&p->lock);
}
```

- [ ] **Step 2: 在 include/task/proc.h 添加函数声明**

文件 `include/task/proc.h`，在第 175 行（`void free_proc(struct proc *p);` 之后）添加：

```c
void reparent_to_init(struct proc *p);
```

- [ ] **Step 3: 在 kthread_exit 中调用 reparent_to_init**

文件 `src/task/kthread.c`，在 `kthread_exit()` 函数中第 106 行（`p->state = PROC_ZOMBIE;`）之前添加：

```c
	/* 在成为僵尸进程前，将孤儿重新挂到 init */
	reparent_to_init(p);
```

修改后上下文：
```c
	/*
	 * kstack and tf are freed by the parent in wait4,
	 * because we are still running on this kstack.
	 */

	/* 在成为僵尸进程前，将孤儿重新挂到 init */
	reparent_to_init(p);

	p->state = PROC_ZOMBIE;
```

- [ ] **Step 4: 编译验证**

```bash
make clean && make -j$(nproc)
```
Expected: 编译成功。

- [ ] **Step 5: Commit**

```bash
git add src/task/proc.c include/task/proc.h src/task/kthread.c
git commit -m "fix(proc): reparent orphans to init on parent exit"
```

---

### Task 7: 修复 sys_wait4 调用 free_proc 回收僵尸 + clone dentry 泄露

**Files:**
- Modify: `src/syscall/proc.c:724-789`（sys_wait4 在 zombie reaping 后调用 free_proc）
- Modify: `src/syscall/proc.c:177-179`（clone 中 pwd 覆盖前先 dentry_put 旧引用）

**Interfaces:**
- Consumes: `free_proc()` (from task/proc.c), `dentry_put()` (from fs/dentry.h)
- Produces: `sys_wait4()` 回收后调用 `free_proc` 释放资源；`sys_clone()` 正确释放根 dentry 引用

- [ ] **Step 1: 在 sys_wait4 中回收后调用 free_proc**

文件 `src/syscall/proc.c`，在 `sys_wait4()` 函数中找到两个 zombie reaping 点（`list_del(&child->sibling); return pid;`），替换为 `list_del + child->parent=NULL + free_proc + return`。

原始（第 745-752 行）：
```c
				if (status_va) {
					if (copyout(p->pagetable, status_va,
						    &exit_code,
					               sizeof(exit_code))) {
						list_del(&child->sibling);
						return -EFAULT;
					}
				}
				list_del(&child->sibling);
				// errorf("wait4: pid=%d returning child pid=%d",
				//        p->pid, pid);
				return pid;
```

改为：
```c
				if (status_va) {
					if (copyout(p->pagetable, status_va,
						    &exit_code,
					               sizeof(exit_code))) {
						list_del(&child->sibling);
						child->parent = NULL;
						free_proc(child);
						return -EFAULT;
					}
				}
				/* 从子进程链表摘除并释放僵尸资源 */
				list_del(&child->sibling);
				child->parent = NULL;
				free_proc(child);
				// errorf("wait4: pid=%d returning child pid=%d",
				//        p->pid, pid);
				return pid;
```

说明：`child->parent = NULL` 防止 `free_proc` 中的 `if (p->parent)` 分支尝试再次 `list_del` sibling（因为我们在 sys_wait4 中已经做了）。

- [ ] **Step 2: 修复 clone 中 alloc_proc 创建的根 dentry 泄露**

文件 `src/syscall/proc.c`，在 `sys_clone()` 函数中（第 177-179 行）：

原始：
```c
	np->pwd = p->pwd;
	if (np->pwd)
		dentry_get(np->pwd);
```

改为（在覆盖 pwd 之前释放 alloc_proc 获得的旧引用）：
```c
	if (np->pwd)
		dentry_put(np->pwd);   /* 释放 alloc_proc 获取的根 dentry */
	np->pwd = p->pwd;
	if (np->pwd)
		dentry_get(np->pwd);
```

- [ ] **Step 3: 编译验证**

```bash
make clean && make -j$(nproc)
```
Expected: 编译成功。

- [ ] **Step 4: Commit**

```bash
git add src/syscall/proc.c
git commit -m "fix(proc): free zombie resources in sys_wait4 and fix clone dentry leak"
```

---

### Task 8: syscall 分发 — SYS_futex + SYS_exit_group + getpid→tgid

**Files:**
- Modify: `src/syscall/syscall.c:107-205`（添加 sys_futex 和 sys_exit_group dispatch）
- Modify: `src/syscall/proc.c:798-801`（getpid 返回 tgid）

**Interfaces:**
- Consumes: `sys_futex()` (from syscall/futex.c), `SYS_futex`/`SYS_exit_group` (from syscall.h)
- Consumes: `struct proc->tgid` (from proc.h)
- Produces: SYS_futex 分发到 sys_futex()；SYS_exit_group 终止线程组；getpid 返回 tgid

- [ ] **Step 1: 在 syscall.c 中添加 sys_futex extern 声明**

文件 `src/syscall/syscall.c`，在第 48-79 行的 extern 声明区域添加：

```c
extern int64_t sys_futex(void);
```

- [ ] **Step 2: 在 dispatch switch 中添加 SYS_futex 和 SYS_exit_group**

文件 `src/syscall/syscall.c`，在 switch 语句中添加：

在 `case SYS_kill:` 附近添加 futex：
```c
		case SYS_futex:    ret = sys_futex();   break;
```

在 `case SYS_exit:` 之后添加 exit_group：
```c
		case SYS_exit_group:
			/* 终止同 tgid 的所有线程（简化实现：先只终止当前线程） */
			sys_exit();
			return;
```

- [ ] **Step 3: 修复 sys_getpid 返回 tgid**

文件 `src/syscall/proc.c`，修改 `sys_getpid()` 函数（第 798-801 行）：

原始：
```c
int64_t sys_getpid(void)
{
	return thiscpu()->proc->pid;
}
```

改为：
```c
int64_t sys_getpid(void)
{
	return thiscpu()->proc->tgid;
}
```

- [ ] **Step 4: 编译验证**

```bash
make clean && make -j$(nproc)
```
Expected: 编译成功。

- [ ] **Step 5: Commit**

```bash
git add src/syscall/syscall.c src/syscall/proc.c
git commit -m "fix(syscall): dispatch SYS_futex/SYS_exit_group and return tgid from getpid"
```

---

### Task 9: sys_set_tid_address 实际实现

**Files:**
- Modify: `src/syscall/syscall.c:186`（set_tid_address 从 stub 改为实际实现）

**Interfaces:**
- Consumes: `struct proc->child_tidp`, `arg_ptr(0)`, `thiscpu()->proc->pid`
- Produces: `sys_set_tid_address()` 存储 child_tidp 并返回 current pid
- Consumes (existing): `kthread_exit()` 中的 `clear_child_tid` 逻辑已存在（kthread.c:86-89）

- [ ] **Step 1: 实现 set_tid_address**

文件 `src/syscall/syscall.c`，将第 186 行：
```c
	case SYS_set_tid_address: ret = stub_ok(); break;
```

改为：
```c
	case SYS_set_tid_address: {
		struct proc *p = thiscpu()->proc;
		p->child_tidp = arg_ptr(0);
		ret = p->pid;
		break;
	}
```

`kthread_exit()` 中清空 child_tidp 的逻辑已存在（`src/task/kthread.c:86-89`），无需额外修改。

- [ ] **Step 2: 编译验证**

```bash
make clean && make -j$(nproc)
```
Expected: 编译成功。

- [ ] **Step 3: Commit**

```bash
git add src/syscall/syscall.c
git commit -m "feat(syscall): implement set_tid_address with child_tidp store"
```

---

### Task 10: Pipe O_NONBLOCK 支持

**Files:**
- Modify: `src/ipc/pipe.c:24-48`（pipe_read 添加 O_NONBLOCK 检查）
- Modify: `src/ipc/pipe.c:57-64`（pipe_write 添加 O_NONBLOCK 检查）
- Potentially Modify: `include/fs/file.h`（确认 O_NONBLOCK 定义存在）

**Interfaces:**
- Consumes: `O_NONBLOCK` 标志 (from file.h), `-EAGAIN` (from errno.h)，`struct file->f_flags`
- Consumes: `struct pipe` 含 `lock`, `rchan`, `wchan`, `rpos`, `wpos`
- Produces: `pipe_read()` 空管道 + O_NONBLOCK → `-EAGAIN`；`pipe_write()` 满管道 + O_NONBLOCK → `-EAGAIN`

- [ ] **Step 1: 确认 O_NONBLOCK 定义**

```bash
grep -rn "O_NONBLOCK" include/ src/ | head -10
```
如果没有定义，在 `include/fs/file.h` 中添加：
```c
#define O_NONBLOCK  0x4000
```

- [ ] **Step 2: 修改 pipe_read 添加 O_NONBLOCK**

文件 `src/ipc/pipe.c`，修改 `pipe_read()` 的空管道检查（第 24-32 行）：

原始：
```c
	while (pi->rpos == pi->wpos) {
		if (pi->nwriters == 0) {
			spinlock_release(&pi->lock);
			return 0;
		}
		sleep(pi->rchan, &pi->lock);
		if (thiscpu()->proc->sig_pending)
			break;
	}
```

改为：
```c
	while (pi->rpos == pi->wpos) {
		if (pi->nwriters == 0) {
			spinlock_release(&pi->lock);
			return 0;
		}
		if (file && (file->f_flags & O_NONBLOCK)) {
			spinlock_release(&pi->lock);
			return -EAGAIN;
		}
		sleep(pi->rchan, &pi->lock);
		if (thiscpu()->proc->sig_pending)
			break;
	}
```

- [ ] **Step 3: 修改 pipe_write 添加 O_NONBLOCK**

文件 `src/ipc/pipe.c`，修改 `pipe_write()` 的满管道检查（第 58-64 行）：

原始：
```c
		while (pi->wpos - pi->rpos == PIPE_SIZE) {
			if (pi->nreaders == 0) {
				spinlock_release(&pi->lock);
				return -EPIPE;
			}
			sleep(pi->wchan, &pi->lock);
		}
```

改为：
```c
		while (pi->wpos - pi->rpos == PIPE_SIZE) {
			if (pi->nreaders == 0) {
				spinlock_release(&pi->lock);
				return -EPIPE;
			}
			if (file && (file->f_flags & O_NONBLOCK)) {
				spinlock_release(&pi->lock);
				return -EAGAIN;
			}
			sleep(pi->wchan, &pi->lock);
		}
```

- [ ] **Step 4: 编译验证**

```bash
make clean && make -j$(nproc)
```
Expected: 编译成功。

- [ ] **Step 5: Commit**

```bash
git add src/ipc/pipe.c
# 如果修改了 file.h:
git add include/fs/file.h
git commit -m "feat(pipe): add O_NONBLOCK support to pipe read/write"
```

---

### Task 11: 最终集成编译与启动验证

**Files:**
- 无新增文件修改（编译 + 功能验证）

**Interfaces:**
- 无新增接口（验证 Task 1-10 的集成）

- [ ] **Step 1: 全量清理编译**

```bash
make clean && make -j$(nproc) 2>&1 | tail -20
```
Expected: 无编译警告，成功链接 kernel 和 `user/autoinit` ELF。

- [ ] **Step 2: QEMU 启动验证**

```bash
timeout 30 ./start_qemu.sh 30 2>&1 | tee /tmp/phase1_test.log
```

Expected: 内核启动不 panic，输出包含：
```
init_user_process: created pid 2
```

- [ ] **Step 3: 测试输出检查**

```bash
grep -E "PANIC|Done|FAIL|OK|init:" /tmp/phase1_test.log
```

Expected: 无 PANIC，前 8 个测试（brk→uname）通过。

- [ ] **Step 4: Commit（如有未提交修改）**

```bash
git status
# 如有遗漏，提交之
```

---

## 依赖关系图

```
Task 1  (build: signal+futex) ── 独立，最先做
Task 2  (sleep race fix)     ── 独立
Task 3  (do_page_fault)      ── 依赖 Task 1（signal.h 定义）；Task 5 依赖它
Task 4  (signal delivery)    ── 依赖 Task 1
Task 5  (COW fork)           ── 依赖 Task 3（COW 断点在 do_page_fault 中）
Task 6  (reparent_to_init)   ── 独立
Task 7  (wait4 free + dentry)── 独立
Task 8  (futex/exit_group)   ── 依赖 Task 1（futex.o 链接）
Task 9  (set_tid_address)    ── 独立
Task 10 (pipe O_NONBLOCK)    ── 独立
Task 11 (集成验证)            ── 依赖所有前序任务
```

推荐执行顺序：1 → 2 → 3 → 4 → 5 → 6 → 7 → 8 → 9 → 10 → 11

## 验收标准

1. `make clean && make -j$(nproc)` 零警告通过
2. `./start_qemu.sh 30` 启动不 panic，显示 "init_user_process: created pid 2"
3. 前 8 个测试稳定通过: brk, write, getpid, exit, close, open, read, uname
4. `getcwd` 不再触发 "user illegal instruction" panic（改为 SIGILL 递送）
5. `yield` 测试在 COW 下完成

---

**Plan created: 2026-06-21**
