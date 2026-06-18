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

	if (p->parent) {
		spinlock_acquire(&p->parent->lock);
		list_del(&p->sibling);
		spinlock_release(&p->parent->lock);
		p->parent = NULL;
	}

	if (p->pagetable && p->pagetable != kpagetable) {
		/*
		 * Clear special kernel mappings before tearing down the page
		 * table.  The trampoline and signal-trampoline pages are shared
		 * with the kernel and must not be freed; the trapframe page is
		 * freed explicitly below.
		 */
		pte_t *pte;
		pte = va2pte(p->pagetable, TRAMPOLINE, false);
		if (pte)
			*pte = 0;
		pte = va2pte(p->pagetable, SIGNAL_TRAMPOLINE, false);
		if (pte)
			*pte = 0;
		pte = va2pte(p->pagetable, TRAPFRAME, false);
		if (pte)
			*pte = 0;

		struct list_head *pos, *n;
		list_for_each_safe(pos, n, &p->vma)
		{
			struct vma *vma = list_entry(pos, struct vma, list);
			vma_remove(p, vma->start, vma->length);
		}
		sfence_vma();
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

void reparent_to_init(struct proc *p)
{
	struct list_head *pos, *n;
	struct proc *init = NULL;

	/* find init process (pid == 2) */
	spinlock_acquire(&proc_list_lock);
	list_for_each(pos, &proc_list) {
		struct proc *c = list_entry(pos, struct proc, proc_list);
		if (c->pid == 2) {
			init = c;
			break;
		}
	}
	spinlock_release(&proc_list_lock);

	if (!init)
		return;

	spinlock_acquire(&p->lock);
	list_for_each_safe(pos, n, &p->children) {
		struct proc *child = list_entry(pos, struct proc, sibling);
		spinlock_acquire(&child->lock);
		child->parent = init;
		spinlock_release(&child->lock);
		list_del(&child->sibling);
		spinlock_acquire(&init->lock);
		list_add_tail(&child->sibling, &init->children);
		spinlock_release(&init->lock);
	}
	spinlock_release(&p->lock);
}
