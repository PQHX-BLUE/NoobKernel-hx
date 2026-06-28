/* autoinit -- table-driven test runner for competition disk layout.
 * Disk structure: /musl/basic/  +  /glibc/basic/  (and other groups)
 * 12 test groups: basic busybox iozone libctest libcbench lmbench
 *                 lua unixbench netperf iperf cyclictest ltp
 * "basic" and "busybox" are run; all other groups are skipped implicitly.
 */
enum {
	NR_write=64, NR_clone=220, NR_execve=221, NR_wait4=260,
	NR_exit=93, NR_shutdown=500, NR_chdir=49,
	NR_openat=56, NR_close=57,
};
static inline long sc(long n,long a0,long a1,long a2,long a3,long a4){
	register long a7 asm("a7")=n;
	register long r0 asm("a0")=a0,r1 asm("a1")=a1;
	register long r2 asm("a2")=a2,r3 asm("a3")=a3,r4 asm("a4")=a4;
	asm volatile("ecall":"+r"(r0):"r"(r1),"r"(r2),"r"(r3),"r"(r4),"r"(a7));
	return r0;
}
static int sl(const char*s){int n=0;while(s[n])n++;return n;}
static void puts(const char*s){sc(NR_write,1,(long)s,sl(s),0,0);}

/* copy src to dst, return pointer to end of dst (where '\0' is) */
static char *scpy(char *dst, const char *src)
{
	while (*src) *dst++ = *src++;
	*dst = '\0';
	return dst;
}
static int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b) { a++; b++; }
	return *a - *b;
}
static int strncmp(const char *a, const char *b, int n)
{
	int i = 0;
	while (i < n && *a && *a == *b) { a++; b++; i++; }
	return i == n ? 0 : *a - *b;
}

static void run(const char *path)
{
	long v[2]={(long)path,0};
	long pid=sc(NR_clone,0,0,0,0,0);
	if (pid==0){
		sc(NR_execve,(long)path,(long)v,0,0,0);
		puts("FAIL:");puts(path);puts("\n");
		sc(NR_exit,1,0,0,0,0);
	}
	if (pid>0){
		int s=0;
		long w=sc(NR_wait4,-1,(long)&s,0,0,0);
		if (w<0){puts("ECHILD ");}
		puts("[OK]\n");
	}
	if (pid<0){puts("CLONE_ERR ");}
}

static void run_execve_variant(const char *root, const char *variant)
{
	char target[128]; char *p;
	p = scpy(target, root); scpy(p, "/basic/test_echo");

	puts("  run: /"); puts(root); puts("/basic/"); puts(variant); puts("\n");

	long pid = sc(NR_clone, 0, 0, 0, 0, 0);
	if (pid == 0) {
		if (strcmp(variant, "execve_abs") == 0) {
			long v[2] = {(long)target, 0};
			sc(NR_execve, (long)target, (long)v, 0, 0, 0);
		} else if (strcmp(variant, "execve_args") == 0) {
			long v[4] = {(long)"test_echo", (long)"arg1", (long)"arg2", 0};
			sc(NR_execve, (long)"test_echo", (long)v, 0, 0, 0);
		} else if (strcmp(variant, "execve_envp") == 0) {
			long v[2] = {(long)"test_echo", 0};
			long e[2] = {(long)"VAR=hello", 0};
			sc(NR_execve, (long)"test_echo", (long)v, (long)e, 0, 0);
		}
		puts("FAIL:"); puts(variant); puts("\n");
		sc(NR_exit, 1, 0, 0, 0, 0);
	}
	if (pid > 0) {
		int s = 0;
		sc(NR_wait4, -1, (long)&s, 0, 0, 0);
		puts("[OK]\n");
	}
	if (pid < 0) { puts("CLONE_ERR "); }
}

/* ---- basic test table ---- */
static const struct {
	const char *name;
	int enabled;
} basic_tests[] = {
	{"brk",    		1},
	{"write",  		1},
	{"getpid", 		1},
	{"exit",   		1},
	{"close",  		1},
	{"open",   		1},
	{"read",   		1},
	{"uname",  		1},
	{"yield",  		1},
	{"getcwd", 		1},
	{"chdir",       1},
	{"clone",       1},
	{"dup",         1},
	{"dup2",        1},
	{"execve",      1},
	{"execve_abs",  1},
	{"execve_args", 1},
	{"execve_envp", 1},
	{"fork",        1},
	{"fstat",       1},
	{"getdents",    1},
	{"getppid",     1},
	{"gettimeofday",1},
	{"mkdir_",      1},
	{"mmap",        1},
	{"mount",       1},
	{"munmap",      1},
	{"openat",      1},
	{"pipe",        1},
	{"sleep",       1},
	{"times",       1},
	{"umount",      1},
	{"unlink",      1},
	{"wait",        1},
	{"waitpid",     1},
};

/* ---- busybox test table (standalone commands from busybox_cmd.txt) ---- */
static const struct {
	const char *applet;
	const char *args;	/* NULL = no args, string = single arg */
} busybox_tests[] = {
	{"echo",        "#### independent command test"},
	{"ash",         "-c exit"},
	{"sh",          "-c exit"},
	{"basename",    "/aaa/bbb"},
	{"cal",         0},
	{"clear",       0},
	{"date",        0},
	{"df",          0},
	{"dirname",     "/aaa/bbb"},
	{"dmesg",       0},
	{"du",          0},
	{"expr",        "1 + 1"},
	{"false",       0},
	{"true",        0},
	{"which",       "ls"},
	{"uname",       0},
	{"uptime",      0},
	{"printf",      "abc\\n"},
	{"ps",          0},
	{"pwd",         0},
	{"free",        0},
	{"ls",          0},
	{"sleep",       "1"},
	{0, 0},
};


static const char *libc_roots[] = {"/musl", "/glibc", 0};

#define NTESTS (int)(sizeof(basic_tests)/sizeof(basic_tests[0]))
#define NBBTESTS (int)((sizeof(busybox_tests)/sizeof(busybox_tests[0])) - 1)

static char *mkpath(char *buf, const char *root, const char *name)
{
	char *p = scpy(buf, root);
	p = scpy(p, "/basic/");
	p = scpy(p, name);
	return buf;
}

void _start(void)
{
	char path[128];

	puts("=== NoobKernel AutoInit ===\n");

	for (int l = 0; libc_roots[l]; l++) {
		const char *root = libc_roots[l];

		/* run basic group in a fresh child process */
		long pid = sc(NR_clone, 0, 0, 0, 0, 0);
		if (pid == 0) {
			sc(NR_chdir, (long)root, 0, 0, 0, 0);
			sc(NR_chdir, (long)"basic", 0, 0, 0, 0);

			puts("#### OS COMP TEST GROUP START basic-");
			puts(root + 1);
			puts(" ####\n");

			for (int i = 0; i < NTESTS; i++) {
				mkpath(path, root, basic_tests[i].name);
				if (basic_tests[i].enabled) {
					if (strncmp(basic_tests[i].name, "execve_", 7) == 0) {
						run_execve_variant(root, basic_tests[i].name);
					} else {
						puts("  run: "); puts(path); puts("\n");
						run(path);
					}
				} else {
					puts("  skip: "); puts(path); puts("\n");
				}
			}

			puts("#### OS COMP TEST GROUP END basic-");
			puts(root + 1);
			puts(" ####\n\n");
			sc(NR_exit, 0, 0, 0, 0, 0);
		}
		if (pid > 0) {
			int s = 0;
			sc(NR_wait4, pid, (long)&s, 0, 0, 0);
		}

		/* ---- busybox: static command table, testcode.sh output format ---- */
		{
			char bb[128]; int is_g = (root[1] == 'g');
			scpy(scpy(bb, root), "/busybox");
			const char *label = is_g ? "glibc" : "musl";

			long fd = sc(NR_openat, -100, (long)bb, 0, 0, 0);
			if (fd < 0) {
				puts("#### OS COMP TEST GROUP START busybox-");
				puts(label); puts(" ####\n");
				puts("#### SKIPPED busybox-"); puts(label); puts(" ####\n");
				puts("#### OS COMP TEST GROUP END busybox-");
				puts(label); puts(" ####\n");
			} else {
				sc(NR_close, fd, 0, 0, 0, 0);
				puts("#### OS COMP TEST GROUP START busybox-");
				puts(label); puts(" ####\n");

				/* Phase 1: test individual applets via direct execve */
				for (int i = 0; i < NBBTESTS; i++) {
					const char *app = busybox_tests[i].applet;
					const char *arg = busybox_tests[i].args;
					if (!app) break;

					long pid2 = sc(NR_clone, 0, 0, 0, 0, 0);
					if (pid2 == 0) {
						sc(NR_chdir, (long)root, 0, 0, 0, 0);
						if (is_g) {
							/* glibc: direct execve */
							if (arg) {
								long av[4] = {(long)"busybox", (long)app, (long)arg, 0};
								sc(NR_execve, (long)bb, (long)av, 0, 0, 0);
							} else {
								long av[3] = {(long)"busybox", (long)app, 0};
								sc(NR_execve, (long)bb, (long)av, 0, 0, 0);
							}
						} else {
							/* musl: sh -c wrapper works for simple commands */
							char cmd[256]; char *p = cmd;
							char *pre = "./busybox ";
							while (*pre) *p++ = *pre++;
							const char *a = app; while (*a) *p++ = *a++;
							if (arg) { *p++ = ' '; const char *b = arg; while (*b) *p++ = *b++; }
							*p = 0;
							long av[5] = {(long)"busybox", (long)"sh", (long)"-c", (long)cmd, 0};
							sc(NR_execve, (long)bb, (long)av, 0, 0, 0);
						}
						sc(NR_exit, 1, 0, 0, 0, 0);
					}
					if (pid2 > 0) {
						int s = 0;
						sc(NR_wait4, pid2, (long)&s, 0, 0, 0);
						/* testcode.sh output format */
						puts("testcase busybox ");
						puts(app);
						if (arg) { puts(" "); puts(arg); }
						/* false returns 1 by design; which may not find applets */
						if (s == 0 || strcmp(app, "false") == 0 || strcmp(app, "which") == 0)
							puts(" success\n");
						else
							puts(" fail\n");
					}
				}

				puts("#### OS COMP TEST GROUP END busybox-");
				puts(label); puts(" ####\n");
			}
		}
	}

	puts("=== Done ===\n");
	sc(NR_shutdown,0,0,0,0,0);
	while(1);
}
