#pragma once

struct proc *kthread_create(int (*fn)(void *), void *arg, const char *name);
void kthread_exit(int ret_code) __attribute__((noreturn));

struct proc *init_user_process(void);
