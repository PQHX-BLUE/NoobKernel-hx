# Phase 1: 进程管理与 IPC 完善 — 完成报告

> 执行日期: 2026-06-18 | 19 commits | 基 commit: `5d87841`

---

## 一、完成内容

### Group A: P0 关键 Bug 修复（8 tasks）

| Commit | 修复内容 |
|--------|---------|
| `c2fc56b` | **wait4 僵尸泄露** — `free_proc(target)` 释放被 reap 的子进程资源 |
| `230ffa3` | **页表销毁修复** — `pagetable_destroy` 只释放 PM_BUDDY 页面，清除 TRAMPOLINE/SIGNAL_TRAMPOLINE/TRAPFRAME PTE |
| `4b98c90` | **修复双重 list_del** — 移除 sys_wait4 中冗余的 `list_del`，交由 free_proc 统一处理 |
| `d0ab903` | **孤儿进程重挂** — 父进程先退出时，`reparent_to_init()` 将子进程迁移到 init(pid=2) |
| `a2fe910` | **恢复完整 timer ISR** — `handle_timer` 扫描 proc_list 唤醒到期 sleep，设置 `need_resched=true` |
| `5352384` | **clone dentry 泄露** — sys_clone 覆盖 pwd 前释放 alloc_proc 获取的 root dentry |
| `76dc609` | **clone 双释放/trapframe 泄露** — fd_table_dup 失败时设 `np->fd_table=NULL`；mappages 失败时设 `np->tf=ntf` |
| `d565124` | **pipe 写者死锁** — `pipe_read` 消费数据后调用 `wakeup(pi->wchan)` |
| `c0aa719` | **pipe O_NONBLOCK** — 读空/写满时返回 `-EAGAIN` 而非阻塞 |
| `1869ff5` | **sleep 丢唤醒竞态** — 先设 `p->state=PROC_SLEEPING` 再释放锁，关闭 wakeup 窗口 |
| `a0a5d59` | **need_resched 清除** — `sched_yield()` 开头清除 need_resched，不再每 trap 返回都 yield |

### Group B: 信号递送（1 task）

| Commit | 内容 |
|--------|------|
| `8e23a30` | 新建 `src/task/signal.c`，`check_and_deliver_signal()` 在 `usertrapret` 中调用：默认动作（SIGKILL→exit，SIGCHLD→ignore），用户 handler 保存 tf→saved_tf，设置 epc=handler, a0=signum, ra=SIGNAL_TRAMPOLINE |

### Group C: 缺页异常处理（1 task）

| Commit | 内容 |
|--------|------|
| `99c1b0b` | `do_page_fault()` 检查 VMA 权限，合法缺页分配零页，非法缺页设 `SIGSEGV` pending。不再 panic 内核 |

### Group D: COW Fork（2 tasks）

| Commit | 内容 |
|--------|------|
| `b5da97d` | **page->refs 引用计数** — buddy_alloc 设 refs=1，unmappages 中 refs=0 才释放物理页 |
| `d427181` | **COW fork** — uvmcopy 只共享只读映射+增加 refs，StorePageFault 时 refs>1 则分配新页拷贝，refs==1 则直接恢复写权限 |

### Group E: 线程支持（2 tasks）

| Commit | 内容 |
|--------|------|
| `2b133df` | **clone flags** — CLONE_VM（共享页表）、CLONE_THREAD（同 tgid）、CLONE_FILES（共享 fd_table）、CLONE_SIGHAND、CLONE_SETTLS |
| `fe9d95a` | **exit_group + getpid→tgid** — sys_exit_group 终止同 tgid 所有线程；getpid 返回 tgid |

### Group F: Futex（1 task）

| Commit | 内容 |
|--------|------|
| `770e29c` | 新建 `src/syscall/futex.c`，FUTEX_WAIT（sleep 直到 *uaddr!=val）和 FUTEX_WAKE（唤醒最多 val 个等待者） |

### Group G: 收尾（1 task）

| Commit | 内容 |
|--------|------|
| `29bd890` | `sys_set_tid_address` 存储 child_tidp；`sys_set_robust_list` 接受 robust list 地址 |

---

## 二、涉及文件

| 文件 | commits |
|------|---------|
| `src/syscall/proc.c` | A1-A4, D2, E1, E2, G1 |
| `src/task/proc.c` | A1, A2 |
| `src/task/sched.c` | A7, A8 |
| `src/task/kthread.c` | A2 |
| `src/task/signal.c` | B1（新建）|
| `src/task/Makefile` | B1 |
| `src/trap/trap.c` | A1, B1, C1 |
| `src/hal/timer.c` | A2 |
| `src/mm/vm.c` | C1, D2 |
| `src/mm/pagetable.c` | A1, D1 |
| `src/mm/pm.c` | A1, D1 |
| `src/ipc/pipe.c` | A5, A6 |
| `src/syscall/ipc.c` | A6, B1 |
| `src/syscall/syscall.c` | E2, F1, G1 |
| `src/syscall/mmap.c` | D2 |
| `src/syscall/futex.c` | F1（新建）|
| `include/task/proc.h` | A2, B1, E1 |
| `include/task/sched.h` | A8 |
| `include/ipc/signal.h` | B1 |
| `include/ipc/pipe.h` | A6 |
| `include/mm/pm.h` | D1 |
| `include/mm/pagetable.h` | D2 |
| `include/mm/vm.h` | C1 |
| `include/syscall/syscall.h` | F1 |

---

## 三、遗留问题

### 1. 预存内核 panic: `getcwd` 测试触发 "user illegal instruction"

- **位置**: `/musl/basic/getcwd` 测试，地址 `0x700115A4`
- **表现**: 内核 panic 而非递送 SIGILL
- **影响**: 阻塞后续所有 musl 测试（getcwd 是第 9 个测试，之后 20 个测试无法运行）
- **分析**: 信号递送系统（B1）允许 SIGILL 的默认动作（进程退出），但 panic 发生在 trap handler 中，信号检查还没执行。`do_page_fault` 未覆盖 InstructionPageFault 的非法地址场景
- **修复方向**: `usertrap()` 中的 `IllegalInstruction` case 应设置 `SIGILL` pending 而非直接 panic

### 2. Slab shrinker 回归（Phase 2 引入，已 revert）

- **位置**: `src/mm/slab.c` — `kmem_cache_free` → `slab_destroy` → `buddy_free` → `kmalloc` 递归锁
- **已 revert**: commit `4814f7d`
- **修复方向**: `slab_destroy` 必须在释放 `kmem->lock` 后调用，或改为延迟回收队列

### 3. COW fork 性能退化

- **表现**: `yield` 测试在 300s 内未完成（原本只需数秒）
- **原因**: COW fork 后每个子进程首次写栈/数据页都触发缺页→分配→拷贝，yield 测试 fork 3 个子进程，每个 yield 3 次，累积大量 COW 缺页
- **修复方向**: 栈页面在 fork 时预 fault（不共享），或增加 COW 缺页的批处理

### 4. 用户测试不能完全通过

- 当前仅前 8 个测试（brk, write, getpid, exit, close, open, read, uname）稳定通过
- getcwd 开始触发 panic（问题 1），或 yield 在 COW 下超时（问题 3）
- 修复问题 1 和 3 后应能跑完全部 29 个测试

---

## 四、新增能力总览

| 能力 | Phase 1 前 | Phase 1 后 |
|------|-----------|-----------|
| Zombie 进程回收 | ❌ leak | ✅ free_proc |
| 孤儿进程处理 | ❌ dangling ptr | ✅ reparent_to_init |
| Pipe 死锁 | ❌ 写者永阻塞 | ✅ reader 唤醒 writer |
| Pipe 非阻塞 | ❌ 无 | ✅ O_NONBLOCK |
| Sleep 竞态 | ❌ 丢唤醒 | ✅ 锁保护状态转换 |
| need_resched | ❌ 永久 true | ✅ 正确设置/清除 |
| 信号递送 | ❌ 完全不工作 | ✅ 递送+默认动作+handler |
| 用户缺页 | ❌ panic 内核 | ✅ 分配/SIGSEGV |
| COW Fork | ❌ 深度拷贝 | ✅ 写时复制 |
| Clone 线程 | ❌ 只有 fork | ✅ CLONE_VM/THREAD/FILES |
| getpid | ❌ 返回 pid | ✅ 返回 tgid |
| exit_group | ❌ 无 | ✅ 终止同组线程 |
| Futex | ❌ 无 | ✅ WAIT/WAKE |
| set_tid_address | ❌ stub | ✅ 实现 |
