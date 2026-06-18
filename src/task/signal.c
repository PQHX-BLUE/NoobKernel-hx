#include <task/proc.h>
#include <task/kthread.h>
#include <mm/vm.h>
#include <misc/log.h>
#include <misc/string.h>
#include <ipc/signal.h>

static void sig_default_action(struct proc *p, int sig)
{
	switch (sig) {
	case SIGKILL:
	case SIGSEGV:
	case SIGILL:
	case SIGTERM:
		kthread_exit(128 + sig);
		break;
	case SIGCHLD:
	case SIGURG:
	case SIGWINCH:
		break;	/* default: ignore */
	default:
		kthread_exit(128 + sig);
		break;
	}
}

void check_and_deliver_signal(struct proc *p)
{
	if (!p || !p->tf || p->in_signal_handler)
		return;

	u64 pending = p->sig_pending & ~p->sig_blocked;
	if (!pending)
		return;

	/* select lowest-numbered pending signal */
	int sig;
	for (sig = 1; sig < NSIG; sig++) {
		if (pending & (1ULL << sig))
			break;
	}
	if (sig >= NSIG)
		return;

	p->sig_pending &= ~(1ULL << sig);

	/* unhandled or default: take default action */
	if (p->sighandlers[sig] == NULL) {
		sig_default_action(p, sig);
		return;
	}

	/* ignore */
	if (p->sighandlers[sig] == SIG_IGN)
		return;

	/* user handler: save tf, jump to handler */
	memcpy(&p->saved_tf, p->tf, sizeof(struct trapframe));
	p->in_signal_handler = true;
	p->tf->epc = (uintptr_t)p->sighandlers[sig];
	p->tf->ra = SIGNAL_TRAMPOLINE;
	p->tf->a0 = sig;
}
