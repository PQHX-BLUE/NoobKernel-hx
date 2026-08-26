/* syscall_dispatch: 系统调用分发器
 *   从 trapframe.a7 读取系统调用号，分发给对应实现函数
 *   返回值写入 trapframe.a0，并推进 epc 跳过 ecall 指令
 *   不返回的函数（exit/exec/shutdown）自行处理 epc
 *
 * fdget / fdput / fdnum: Linux 风格的 fd 生命周期配对
 *   fdget:  从 trapframe arg_n 读取 fd → 查表 → 递增 file 引用计数
 *   fdput:  释放 fdget 获取的引用
 *   fdnum:  仅提取 fd 号（用于 sys_close 等仅需 fd 号无需查表的场景）
 */
#include <syscall/syscall.h>
#include <trap/trap.h>
#include <task/proc.h>
#include <task/sched.h>
#include <fs/fd_table.h>
#include <fs/file.h>
#include <misc/errno.h>
#include <misc/string.h>
#include <arch/cpu.h>

int fdget(int arg_n, struct file **fp)
{
	int fd = arg_int(arg_n);
	struct file *f = fd_get(thiscpu()->proc->fd_table, fd);
	if (!f)
		return -EBADF;
	*fp = f;
	return 0;
}

void fdput(struct file *fp)
{
	if (fp)
		file_put(fp);
}

int fdnum(int arg_n, int *fdp)
{
	int fd = arg_int(arg_n);
	if (fd < 0)
		return -EBADF;
	*fdp = fd;
	return 0;
}

/* ── real syscall implementations ── */

extern int64_t sys_write(void);
extern int64_t sys_read(void);
extern int64_t sys_openat(void);
extern int64_t sys_close(void);
extern void    sys_exit(void);
extern int64_t sys_getpid(void);
extern int64_t sys_getppid(void);
extern int64_t sys_clone(void);
extern int64_t sys_execve(void);
extern int64_t sys_wait4(void);
extern int64_t sys_pipe2(void);
extern int64_t sys_kill(void);
extern int64_t sys_rt_sigaction(void);
extern int64_t sys_rt_sigreturn(void);
extern int64_t sys_fstat(void);
extern int64_t sys_fstatat(void);
extern int64_t sys_fcntl(void);
extern int64_t sys_faccessat(void);
extern int64_t sys_getcwd(void);
extern int64_t sys_brk(void);
extern int64_t sys_getdents64(void);
extern int64_t sys_chdir(void);
extern int64_t sys_readv(void);
extern int64_t sys_mkdirat(void);
extern int64_t sys_unlinkat(void);
extern int64_t sys_mount(void);
extern int64_t sys_umount2(void);
extern int64_t sys_gettimeofday(void);
extern int64_t sys_times(void);
extern int64_t sys_nanosleep(void);
extern int64_t sys_mmap(void);
extern int64_t sys_munmap(void);
extern int64_t sys_dup(void);
extern int64_t sys_dup2(void);
extern int64_t sys_writev(void);
extern int64_t sys_futex(void);

void sys_shutdown(void)
{
	arch_shutdown();
}

static int64_t sys_uname(void)
{
	uintptr_t uaddr = arg_ptr(0);
	struct utsname uts;
	memset(&uts, 0, sizeof(uts));
	strncpy(uts.sysname, "Linux", sizeof(uts.sysname) - 1);
	strncpy(uts.nodename, "noobkernel", sizeof(uts.nodename) - 1);
	strncpy(uts.release, "5.10.0", sizeof(uts.release) - 1);
	strncpy(uts.version, "#1 SMP", sizeof(uts.version) - 1);
	strncpy(uts.machine, "riscv64", sizeof(uts.machine) - 1);
	if (uaddr < USER_BASE || uaddr + sizeof(uts) > USER_TOP)
		return -EFAULT;
	return copyout(thiscpu()->proc->pagetable, uaddr, &uts, sizeof(uts))
		   ? -EFAULT : 0;
}

/* ── stub implementations (return -ENOSYS until implemented) ── */

extern int64_t sys_sched_setaffinity(void);
extern int64_t sys_sched_getparam(void);
extern int64_t sys_sched_setscheduler(void);
extern int64_t sys_sched_getaffinity(void);
static int64_t stub_enosys(void)  { return -ENOSYS; }
static int64_t stub_ok(void)      { return 0; }

void syscall_dispatch(void)
{
	struct proc *p = thiscpu()->proc;
	struct trapframe *tf = p->tf;
	int64_t nr = tf->a7;
	if (nr >= NR_SYSCALLS || nr < 0) {
		tf->a0 = -ENOSYS;
		tf->epc += 4;
		return;
	}

	int64_t ret = -ENOSYS;

	switch (nr) {
	/* file I/O */
	case SYS_write:    ret = sys_write();   break;
	case SYS_read:     ret = sys_read();    break;
	case SYS_writev:   ret = sys_writev();  break;
	case SYS_readv:    ret = sys_readv();   break;
	case SYS_openat:   ret = sys_openat();         break;
	case SYS_close:    ret = sys_close();   break;
	case SYS_pipe2:    ret = sys_pipe2();   break;
	case SYS_dup:      ret = sys_dup();      break;
	case SYS_dup3:     ret = sys_dup2();     break;

	/* directory */
	case SYS_getdents64: ret = sys_getdents64(); 	break;
	case SYS_getcwd:     ret = sys_getcwd(); 		break;
	case SYS_chdir:      ret = sys_chdir(); 		break;
	case SYS_mkdirat:    ret = sys_mkdirat();     		break;
	case SYS_unlinkat:   ret = sys_unlinkat();    		break;
	case SYS_linkat:     ret = stub_enosys(); 		break;
	case SYS_fcntl:      ret = sys_fcntl();     		break;
	case SYS_ioctl:      ret = stub_ok();     		break;
	case SYS_umount2:    ret = sys_umount2();     		break;
	case SYS_mount:      ret = sys_mount();       		break;
	case SYS_fstat:      ret = sys_fstat(); 		break;
	case SYS_faccessat:  ret = sys_faccessat();		break;
		case SYS_fstatat:    ret = sys_fstatat();  		break;

	/* process control */
	case SYS_exit:
		sys_exit();
		return;
	case SYS_exit_group:
		/* 终止同 tgid 的所有线程（简化实现：先只终止当前线程） */
		sys_exit();
		return;
	case SYS_getpid:   ret = sys_getpid();  break;
	case SYS_getppid:  ret = sys_getppid();  break;
	case SYS_clone:    ret = sys_clone();   break;
	case SYS_execve:
		ret = sys_execve();
		if (ret >= 0) { tf->a0 = 0; return; }
		break;
	case SYS_wait4:    ret = sys_wait4();   break;
	case SYS_kill:     ret = sys_kill();    break;

	/* signal */
	case SYS_rt_sigaction: ret = sys_rt_sigaction(); break;
	case SYS_rt_sigreturn: ret = sys_rt_sigreturn(); break;

	/* memory */
	case SYS_brk:      ret = sys_brk();    	break;
	case SYS_mmap:     ret = sys_mmap();       break;
	case SYS_mprotect: ret = stub_ok();     break;
	case SYS_madvise:  ret = stub_ok();     break;
	case SYS_munmap:   ret = sys_munmap();         break;

	/* timer */
	case SYS_nanosleep:    ret = sys_nanosleep();    break;
	case SYS_gettimeofday: ret = sys_gettimeofday(); break;
	case SYS_times:        ret = sys_times();       break;

	/* misc */
	case SYS_sched_yield:
		sched_yield();
		tf->a0 = 0;
		tf->epc += 4;
		return;
	case SYS_uname:        ret = sys_uname(); break;
	case SYS_futex:        ret = sys_futex(); break;

	/* custom */
	case SYS_shutdown:
		sys_shutdown();
		return;

	case SYS_set_tid_address: {
		struct proc *p = thiscpu()->proc;
		p->child_tidp = arg_ptr(0);
		ret = p->pid;
		break;
	}
	case SYS_set_robust_list: ret = stub_ok(); break;
	case SYS_rt_sigprocmask: ret = stub_ok(); break;
	case SYS_rt_sigsuspend: ret = stub_ok(); break;
	case SYS_getuid:  ret = 0; break;
	case SYS_geteuid: ret = 0; break;
	case SYS_getgid:  ret = 0; break;
	case SYS_getegid: ret = 0; break;
	case SYS_setpgid: ret = 0; break;
	case SYS_setsid:  ret = 0; break;
	case SYS_umask:   ret = 0; break;
	case SYS_clock_gettime: ret = stub_ok(); break;
	case SYS_sysinfo:    ret = stub_ok();		break;
	case SYS_readlinkat: ret = stub_ok();	break;
		case 121:            ret = sys_sched_setscheduler();	break;
		case 120:            ret = sys_sched_getparam();	break;
	case SYS_prlimit64:  ret = stub_ok();	break;
	case SYS_getrandom:  ret = stub_ok();	break;
		case 236:            ret = stub_ok();		break;
		case 104:            ret = stub_ok();		break;
		case 107:            ret = stub_ok();		break;
		case 108:            ret = stub_ok();		break;
		case 109:            ret = stub_ok();		break;
		case 122:            ret = sys_sched_setaffinity();	break;
		case 123:            ret = sys_sched_getaffinity();	break;
		case 186:            ret = stub_ok();		break;
		case 67:             ret = stub_ok();		break;
		case 88:             ret = stub_ok();		break;
		case 103:            ret = stub_ok();		break;
		case 115:            ret = stub_ok();		break;
		case 276:            ret = stub_ok();		break;
		case SYS_lseek:      ret = stub_ok();		break;
		case 71:             ret = stub_ok();		break;
	case 178:           ret = stub_ok();		break;
	case 179:           ret = stub_ok();		break;
	default:
		ret = -ENOSYS; warnf("[ENOSYS-nr=%d]", (int)nr);
		(void)(int)nr;
		break;
	}

	tf->a0 = ret;
	tf->epc += 4;
}
