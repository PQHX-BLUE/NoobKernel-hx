/* Futex support: FUTEX_WAIT / FUTEX_WAKE
 *
 * Foundation for pthread mutex, condvar, and other synchronization primitives.
 *
 * FUTEX_WAIT:
 *   Atomically checks that *uaddr == val, then sleeps until FUTEX_WAKE.
 *   Returns -EAGAIN if *uaddr != val at check time.
 *   Spurious wakeups are possible (all futex waiters share one channel).
 *
 * FUTEX_WAKE:
 *   Wakes all waiters sleeping on the futex channel; returns the count
 *   of waiters whose uaddr matches the given address (capped at val).
 *
 * Locking protocol:
 *   futex_lock protects the waiter list.  sleep() sets p->chan and
 *   p->state before releasing the lock, so a concurrent wakeup cannot
 *   miss the sleeper (no lost-wakeup window).
 */

#include <syscall/syscall.h>
#include <task/proc.h>
#include <task/sched.h>
#include <sync/spinlock.h>
#include <misc/list.h>
#include <misc/errno.h>

#define FUTEX_WAIT           0
#define FUTEX_WAKE           1
#define FUTEX_PRIVATE_FLAG   128

static spinlock_t futex_lock = SPINLOCK_INITIALIZER("futex");
static struct list_head futex_waiters;
static bool futex_init_done = false;

struct futex_waiter {
	struct list_head list;
	uintptr_t uaddr;
};

int64_t sys_futex(void)
{
	uintptr_t uaddr = arg_ptr(0);
	int op = arg_int(1);
	uint32_t val = (uint32_t)arg_int(2);
	struct proc *p = thiscpu()->proc;
	int cmd = op & ~FUTEX_PRIVATE_FLAG;

	if ((cmd == FUTEX_WAIT || cmd == FUTEX_WAKE) && (uaddr & 0x3))
		return -EINVAL;

	switch (cmd) {
	case FUTEX_WAIT: {
		spinlock_acquire(&futex_lock);

		/* lazy one-time init of the waiter list */
		if (!futex_init_done) {
			INIT_LIST_HEAD(&futex_waiters);
			futex_init_done = true;
		}

		/* atomically check *uaddr == val under the lock */
		uint32_t cur;
		if (copyin(p->pagetable, &cur, uaddr, sizeof(uint32_t)) < 0) {
			spinlock_release(&futex_lock);
			return -EFAULT;
		}
		if (cur != val) {
			spinlock_release(&futex_lock);
			return -EAGAIN;
		}

		/* add to waiter list, then sleep (releases + reacquires lock) */
		struct futex_waiter w = { .uaddr = uaddr };
		list_add_tail(&w.list, &futex_waiters);
		sleep(&futex_waiters, &futex_lock);

		/* woken up — remove from list and return */
		list_del(&w.list);
		spinlock_release(&futex_lock);
		return 0;
	}
	case FUTEX_WAKE: {
		int count = 0;

		spinlock_acquire(&futex_lock);

		if (!futex_init_done) {
			spinlock_release(&futex_lock);
			return 0;
		}

		/* count matching waiters (capped at val) */
		struct list_head *pos;
		list_for_each(pos, &futex_waiters) {
			struct futex_waiter *w =
				list_entry(pos, struct futex_waiter, list);
			if (w->uaddr == uaddr) {
				count++;
				if (count >= (int)val)
					break;
			}
		}

		/* wake all futex waiters; spurious wakeups are spec-legal */
		wakeup(&futex_waiters);
		spinlock_release(&futex_lock);
		return count;
	}
	default:
		return -ENOSYS;
	}
}
