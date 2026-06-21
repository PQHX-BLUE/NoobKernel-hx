#include <task/sched.h>
#include <misc/list.h>
#include <misc/log.h>
#include <trap/trap.h>
#include <mm/kalloc.h>
#include <hal/riscv.h>

struct {
	struct list_head queue;
	spinlock_t lock;
} __attribute__((aligned(CACHE_LINE_SIZE))) runq[CPU_NUM];

static struct list_head sleep_timer_list;
static spinlock_t sleep_timer_lock = SPINLOCK_INITIALIZER("sleep_timer");

void init_runq()
{
	for (int i = 0; i < CPU_NUM; i++) {
		INIT_LIST_HEAD(&runq[i].queue);
		runq[i].lock = SPINLOCK_INITIALIZER("runq");
	}
	INIT_LIST_HEAD(&sleep_timer_list);
}

bool is_runq_empty(int hartid) { return list_empty(&runq[hartid].queue); }

void enqueue_proc(int hartid, struct proc *p)
{
	spinlock_acquire(&runq[hartid].lock);
	list_add_tail(&p->runq, &runq[hartid].queue);
	spinlock_release(&runq[hartid].lock);
}

struct proc *dequeue_proc(int hartid)
{
	spinlock_acquire(&runq[hartid].lock);
	if (is_runq_empty(hartid)) {
		spinlock_release(&runq[hartid].lock);
		return NULL;
	}
	struct list_head *lh = runq[hartid].queue.next;
	list_del(lh);
	spinlock_release(&runq[hartid].lock);
	struct proc *p = container_of(lh, struct proc, runq);
	return p;
}

void sched_yield()
{
	struct cpu *c = thiscpu();
	struct proc *p = c->proc;
	if (p) {
		// errorf("sched_yield: pid=%d state=%d", p->pid, p->state);
		switch (p->state) {
		case PROC_RUNNING:
			p->state = PROC_RUNNABLE;
			enqueue_proc(r_tp(), p);
			break;
		default:
			break;
		}
	} else {
		panic("null proc pointer in %s", __func__);
	}

	/* c->proc is set inside context_switch_yield; clearing it here
	 * creates a window where a nested timer IRQ → sched_yield panics */
	context_switch_yield(p);
}

void context_switch_yield(struct proc *old)
{
	struct cpu *c = thiscpu();
	struct proc *next;

	next = dequeue_proc(r_tp());
	if (!next) {
		next = &c->idle;
		// errorf("ctx_switch: pid=%d → IDLE (runq empty)", old->pid);
	} else {
		// errorf("ctx_switch: pid=%d → pid=%d state=%d",
		//        old->pid, next->pid, next->state);
	}
	spinlock_acquire(&next->lock);
	if (next != &c->idle) {
		next->state = PROC_RUNNING;
	}
	c->need_resched = false;
	c->proc = next;
	spinlock_release(&next->lock);
	context_switch(&old->ctx, &next->ctx);
}

void sleep(void *chan, spinlock_t *lock)
{
	struct proc *p = thiscpu()->proc;
	if (!p)
		panic("sleep: no current proc");

	// errorf("sleep: pid=%d on chan=%p state=%d", p->pid, chan, p->state);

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

void wakeup(void *chan)
{
	// errorf("wakeup: scanning for chan=%p", chan);
	spinlock_acquire(&proc_list_lock);
	struct list_head *pos, *n;
	list_for_each_safe(pos, n, &proc_list)
	{
		struct proc *p = list_entry(pos, struct proc, proc_list);
		if (p->state == PROC_SLEEPING && p->chan == chan) {
			spinlock_acquire(&p->lock);
			if (p->state == PROC_SLEEPING && p->chan == chan) {
				// errorf("wakeup: found pid=%d chan=%p",
				//        p->pid, p->chan);
				p->state = PROC_RUNNABLE;
				enqueue_proc(r_tp(), p);
			}
			spinlock_release(&p->lock);
		}
	}
	spinlock_release(&proc_list_lock);
}

void check_sleep_timers(void)
{
	spinlock_acquire(&sleep_timer_lock);
	struct list_head *pos, *n;
	list_for_each_safe(pos, n, &sleep_timer_list) {
		struct sleep_timer *t = list_entry(pos, struct sleep_timer, list);
		if (arch_time_read() >= t->wakeup_time) {
			list_del(&t->list);
			wakeup(t->chan);
			kfree(t);
		}
	}
	spinlock_release(&sleep_timer_lock);
}

void cancel_sleep_timer(struct proc *p)
{
	spinlock_acquire(&sleep_timer_lock);
	if (p->sleep_tmr) {
		list_del(&p->sleep_tmr->list);
		kfree(p->sleep_tmr);
		p->sleep_tmr = NULL;
	}
	spinlock_release(&sleep_timer_lock);
}

void add_sleep_timer(struct sleep_timer *t)
{
	spinlock_acquire(&sleep_timer_lock);
	list_add_tail(&t->list, &sleep_timer_list);
	spinlock_release(&sleep_timer_lock);
}