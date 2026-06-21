static inline long syscall(long n, long a0, long a1, long a2, long a3, long a4,
			   long a5)
{
	register long a7 asm("a7") = n;
	register long a0_r asm("a0") = a0;
	register long a1_r asm("a1") = a1;
	register long a2_r asm("a2") = a2;
	register long a3_r asm("a3") = a3;
	register long a4_r asm("a4") = a4;
	register long a5_r asm("a5") = a5;
	asm volatile("ecall" : "+r"(a0_r)
		     : "r"(a1_r), "r"(a2_r), "r"(a3_r), "r"(a4_r), "r"(a5_r),
		       "r"(a7));
	return a0_r;
}

#define SYS_write      64
#define SYS_clone      220
#define SYS_execve     221
#define SYS_wait4      260
#define SYS_exit        93
#define SYS_shutdown   500

#define sys_write(fd, buf, len) \
	syscall(SYS_write, (fd), (long)(buf), (len), 0, 0, 0)
#define sys_clone() \
	syscall(SYS_clone, 0, 0, 0, 0, 0, 0)
#define sys_execve(p, a, e) \
	syscall(SYS_execve, (long)(p), (long)(a), (long)(e), 0, 0, 0)
#define sys_wait(s) \
	syscall(SYS_wait4, (long)(s), 0, 0, 0, 0, 0)
#define sys_exit(s) \
	syscall(SYS_exit, (s), 0, 0, 0, 0, 0)
#define sys_shutdown() \
	syscall(SYS_shutdown, 0, 0, 0, 0, 0, 0)

static void _puts(const char *s) { while (*s) sys_write(1, s++, 1); }

struct av_t { volatile long v[8]; };

void _start(void)
{
	_puts("=== DynTest ===\n");
	struct av_t av;
	av.v[0] = (long)"/mindyn";
	av.v[1] = 0;
	av.v[2] = 0;
	long pid = sys_clone();
	if (pid == 0) {
		sys_execve("/mindyn", (long)av.v, 0);
		_puts("exec failed\n");
		sys_exit(1);
	}
	if (pid > 0) {
		sys_wait(0);
		_puts("dyn_exec: child exit\n");
	}
	sys_shutdown();
}
