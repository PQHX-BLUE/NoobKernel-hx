static inline long syscall(long n, long a0, long a1, long a2, long a3,
			   long a4, long a5)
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

#define PROT_READ  0x1
#define PROT_WRITE 0x2
#define PROT_EXEC  0x4
#define MAP_PRIVATE    0x02
#define MAP_ANONYMOUS  0x20

#define SYS_write      64
#define SYS_openat     56
#define SYS_close      57
#define SYS_mmap      222
#define SYS_munmap    215
#define SYS_exit       93
#define SYS_shutdown  500

#define sys_write(fd, buf, len) \
	syscall(SYS_write, (fd), (long)(buf), (len), 0, 0, 0)
#define sys_open(p, f) \
	syscall(SYS_openat, -100, (long)(p), (f), 0, 0, 0)
#define sys_close(fd) \
	syscall(SYS_close, (fd), 0, 0, 0, 0, 0)
#define sys_mmap(addr, len, prot, flags, fd, off) \
	syscall(SYS_mmap, (long)(addr), (len), (prot), (flags), (fd), (off))
#define sys_exit(s)     syscall(SYS_exit, (s), 0, 0, 0, 0, 0)
#define sys_shutdown()  syscall(SYS_shutdown, 0, 0, 0, 0, 0, 0)

static void _puts(const char *s) { while (*s) sys_write(1, s++, 1); }

void _start(void)
{
	_puts("mmap_file_test: starting\n");

	int fd = sys_open("/mindyn", 0);
	if (fd < 0) {
		_puts("open failed\n");
		sys_shutdown();
		return;
	}

	long addr = sys_mmap(0, 4096, PROT_READ, MAP_PRIVATE, fd, 0);
	if (addr < 0 || addr & 4095) {
		_puts("mmap file: FAIL\n");
		sys_close(fd);
		sys_shutdown();
		return;
	}

	volatile unsigned char *p = (volatile unsigned char *)addr;
	if (p[0] != 0x7f || p[1] != 'E' || p[2] != 'L' || p[3] != 'F') {
		_puts("mmap file BAD ELF magic: ");
		char buf[3];
		buf[0] = "0123456789abcdef"[p[0] >> 4];
		buf[1] = "0123456789abcdef"[p[0] & 15];
		buf[2] = '\n';
		sys_write(1, buf, 3);
		sys_shutdown();
		return;
	}

	_puts("mmap_file: PASS\n");
	sys_close(fd);
	sys_shutdown();
}
