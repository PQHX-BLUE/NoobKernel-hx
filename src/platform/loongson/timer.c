#include <arch/cpu.h>
#include <hal/timer.h>
#include <task/sched.h>
#include <misc/cputime.h>
#include <misc/log.h>

static volatile tick_t kernel_tick;

inline tick_t tick(void)
{
	return kernel_tick;
}

void timer_init(void)
{
	kernel_tick = arch_time_read();
	panic("loongson timer init is not implemented");
}

void handle_timer(void)
{
	struct cpu *c = thiscpu();
	kernel_tick++;
	c->need_resched = true;
}
