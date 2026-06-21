#pragma once

#include <task/proc.h>

struct sleep_timer {
	struct list_head list;
	u64 wakeup_time;
	void *chan;
};

extern void context_switch(struct context *old, struct context *new);
extern void context_switch_to(struct context *new);
void init_runq();
bool is_runq_empty(int hartid);
void enqueue_proc(int hartid, struct proc *p);
struct proc *dequeue_proc(int hartid);
void sched_yield();
void context_switch_yield(struct proc *old);
void sleep(void *chan, spinlock_t *lock);
void wakeup(void *chan);
void check_sleep_timers(void);
void cancel_sleep_timer(struct proc *p);
void add_sleep_timer(struct sleep_timer *t);
