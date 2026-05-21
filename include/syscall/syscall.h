#pragma once

#include <misc/stddef.h>

enum syscall_nr {
	SYS_write = 0,
	SYS_read,
	SYS_open,
	SYS_close,
	SYS_exit,
	SYS_getpid,
	SYS_fork,
	SYS_exec,
	SYS_wait,
	NR_SYSCALLS,
};

void syscall_dispatch(void);
int copyin(pagetable_t pagetable, void *dst, uintptr_t srcva, size_t len);
int copyout(pagetable_t pagetable, uintptr_t dstva, const void *src,
	    size_t len);
int copyinstr(pagetable_t pagetable, char *dst, uintptr_t srcva, size_t max);
