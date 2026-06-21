#include <task/proc.h>
#include <task/sched.h>
#include <config.h>
#include <hal/riscv.h>
#include <mm/kalloc.h>
#include <mm/pagetable.h>
#include <mm/buddy.h>
#include <mm/vm.h>
#include <mm/vma.h>
#include <sync/atomic.h>
#include <misc/string.h>
#include <fs/fd_table.h>
#include <fs/vfs.h>
#include <platform/qemu_virt.h>

static struct cpu cpus[CPU_NUM];
extern void idle_loop(void);
static atomic64_t next_pid = ATOMIC64_INIT(PID_MIN);

struct list_head proc_list;
spinlock_t proc_list_lock = SPINLOCK_INITIALIZER("proc_list");

pid_t alloc_pid(void)
{
	int64_t current;
	int pid;

	do {
		current = atomic64_read(&next_pid);

		if (current > PID_MAX) {
			// 理论上几乎不可能发生（需分配 21 亿次）
			// 可选择 panic、回绕或返回错误
			// 这里简单回绕到 PID_MIN
			current = atomic64_cmpxchg(&next_pid, current, PID_MIN);
			// 重试
			continue;
		}

		// 尝试将 next_pid 从 current 增加到 current+1
		int64_t new_val = current + 1;
		if (atomic64_cmpxchg(&next_pid, current, new_val) == current) {
			pid = (int)
			    current; // safe: current <= PID_MAX = INT32_MAX
			break;
		}
		// 否则重试（其他 CPU 修改了 next_pid）

	} while (1);

	return pid;
}

void init_cpu(u64 id)
{
	struct cpu *c = &cpus[id];
	c->need_resched = false;
	c->idle.ctx.ra = (uintptr_t)idle_loop;
	c->idle.ctx.sp = (uintptr_t)c->idle_stack + IDLE_STACK_SIZE;
	c->idle.ctx.sstatus = SSTATUS_SIE;
	c->idle.state = PROC_IDLE;
	strcpy(c->idle.comm, "idle");
	c->idle.parent = NULL;
	INIT_LIST_HEAD(&c->idle.sibling);
	INIT_LIST_HEAD(&c->idle.children);
	INIT_LIST_HEAD(&c->idle.proc_list);
	c->idle.lock = SPINLOCK_INITIALIZER("idle");
	c->proc = &c->idle;
	w_gp((uintptr_t)&c->idle.ktf);
	w_tp(id);
}

inline struct cpu *thiscpu() { return &cpus[r_tp()]; }

struct proc *alloc_proc()
{
	struct proc *p = kzalloc(sizeof(struct proc));
	if (!p)
		return NULL;

	p->state = PROC_UNUSED;
	p->ctx.gp = (uintptr_t)&p->ktf;
	p->ctx.sstatus = SSTATUS_SIE;

	p->fd_table = fd_table_alloc();
	if (!p->fd_table) {
		kfree(p);
		return NULL;
	}

	p->pwd = vfs_get_root();
	if (p->pwd) {
		dentry_get(p->pwd);
	}

	INIT_LIST_HEAD(&p->vma);
	p->brk = 0;
	INIT_LIST_HEAD(&p->children);
	INIT_LIST_HEAD(&p->sibling);
	INIT_LIST_HEAD(&p->proc_list);

	spinlock_acquire(&proc_list_lock);
	list_add_tail(&p->proc_list, &proc_list);
	spinlock_release(&proc_list_lock);

	return p;
}

// 调用前需确保进程不在调度队列中，且没有子进程
void free_proc(struct proc *p)
{
	if (!p)
		return;

	if (p->sleep_tmr)
		cancel_sleep_timer(p);

	if (p->parent) {
		spinlock_acquire(&p->parent->lock);
		list_del(&p->sibling);
		spinlock_release(&p->parent->lock);
		p->parent = NULL;
	}

	if (p->pagetable && p->pagetable != kpagetable) {
		struct list_head *pos, *n;
		list_for_each_safe(pos, n, &p->vma)
		{
			struct vma *vma = list_entry(pos, struct vma, list);
			vma_remove(p, vma->start, vma->length);
		}
		/*
		 * Clear TRAMPOLINE / SIGNAL_TRAMPOLINE / TRAPFRAME PTEs
		 * BEFORE pagetable_destroy so it won't kfree_page() them.
		 * TRAMPOLINE and SIGNAL_TRAMPOLINE belong to kpagetable
		 * (kernel-owned), and TRAPFRAME is freed explicitly below.
		 */
		pte_t *tf_pte = va2pte(p->pagetable, TRAPFRAME, false);
		if (tf_pte && (*tf_pte & PTE_M))
			*tf_pte = 0;
		pte_t *tr_pte = va2pte(p->pagetable, TRAMPOLINE, false);
		if (tr_pte && (*tr_pte & PTE_M))
			*tr_pte = 0;
		pte_t *st_pte = va2pte(p->pagetable, SIGNAL_TRAMPOLINE, false);
		if (st_pte && (*st_pte & PTE_M))
			*st_pte = 0;
		pagetable_destroy(p->pagetable);
	}

	if (p->kstack)
		buddy_free(p->kstack);

	if (p->tf)
		kfree_page(p->tf);

	if (p->pwd)
		dentry_put(p->pwd);

	if (p->fd_table)
		fd_table_free(p->fd_table);

	spinlock_acquire(&proc_list_lock);
	list_del(&p->proc_list);
	spinlock_release(&proc_list_lock);

	kfree(p);
}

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
