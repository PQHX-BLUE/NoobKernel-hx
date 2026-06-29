#pragma once

#include <misc/stddef.h>
#include <task/proc.h>
#include <mm/vm.h>

/* Linux 5.10 syscall numbers (RISC‑V asm‑generic table) */

#define SYS_write         64
#define SYS_read          63
#define SYS_openat        56
#define SYS_close         57
#define SYS_exit          93
#define SYS_exit_group    94
#define SYS_getpid        172
#define SYS_clone         220
#define SYS_execve        221
#define SYS_wait4         260
#define SYS_pipe2         59
#define SYS_kill          129
#define SYS_rt_sigaction  134
#define SYS_rt_sigreturn  139

/* stub entries required by busybox / libc probing */
#define SYS_getcwd        17
#define SYS_dup           23
#define SYS_dup3          24
#define SYS_ioctl         29
#define SYS_fcntl         25
#define SYS_mkdirat       34
#define SYS_unlinkat      35
#define SYS_linkat        37
#define SYS_umount2       39
#define SYS_mount         40
#define SYS_faccessat     48
#define SYS_chdir         49
#define SYS_readlinkat    78
#define SYS_getdents64    61
#define SYS_lseek         62
#define SYS_readv         65
#define SYS_writev        66
#define SYS_fstatat       79
#define SYS_fstat         80
#define SYS_nanosleep     101
#define SYS_sched_yield   124
#define SYS_rt_sigsuspend 133
#define SYS_rt_sigprocmask 135
#define SYS_set_tid_address 96
#define SYS_set_robust_list 99
#define SYS_futex          98
#define SYS_times         153
#define SYS_uname         160
#define SYS_gettimeofday  169
#define SYS_getuid        174
#define SYS_geteuid       175
#define SYS_getgid        176
#define SYS_getegid       177
#define SYS_getppid       173
#define SYS_setpgid       154
#define SYS_setsid        157
#define SYS_clock_gettime 113
#define SYS_clock_gettime64 113
#define SYS_umask         166
#define SYS_brk           214
#define SYS_munmap        215
#define SYS_mmap          222
#define SYS_mprotect      226
#define SYS_madvise       233

/* custom NoobKernel extension */
#define SYS_shutdown      500

#define NR_SYSCALLS       512

struct utsname {
	char sysname[65];
	char nodename[65];
	char release[65];
	char version[65];
	char machine[65];
	char domainname[65];
};

void syscall_dispatch(void);

/* ── Layer 1: zero-overhead raw argument extraction ── */

static inline u64 arg_raw(int n)
{
	struct trapframe *tf = thiscpu()->proc->tf;
	u64 *base = (u64 *)tf;
	return base[14 + n];
}

#define arg_int(n)   ((int)       arg_raw(n))
#define arg_uint(n)  ((unsigned)  arg_raw(n))
#define arg_size(n)  ((size_t)    arg_raw(n))
#define arg_ptr(n)   ((uintptr_t) arg_raw(n))
#define arg_pid(n)   ((pid_t)     arg_raw(n))

/* ── Layer 2: validated cross-space data fetch / store ── */

int fetch_data(void *dst, int arg_n, size_t len);
int fetch_str(char *dst, int arg_n, size_t max);
int store_data(int arg_n, const void *src, size_t len);

/* ── Layer 3: fd lifecycle helpers ── */

struct file;
int  fdget(int arg_n, struct file **fp);
void fdput(struct file *fp);
int  fdnum(int arg_n, int *fdp);

/* original low-level copy (kept for special cases / bulk copies) */
int copyin(pagetable_t pagetable, void *dst, uintptr_t srcva, size_t len);
int copyout(pagetable_t pagetable, uintptr_t dstva, const void *src,
	    size_t len);
int copyinstr(pagetable_t pagetable, char *dst, uintptr_t srcva, size_t max);
#define SYS_sysinfo      116
#define SYS_prlimit64     261
#define SYS_getrandom     278
