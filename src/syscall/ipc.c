/* 进程间通信相关系统调用：sys_pipe / sys_kill / sys_sigaction / sys_sigreturn
 *
 * sys_pipe: 创建管道
 *   分配 pipe 结构 + 两个 file 对象（读端/写端）
 *   读端挂 pipe_read_fops（.read = pipe_read）, 写端挂 pipe_write_fops
 *   文件描述符通过 store_data 写回用户空间的 int[2]
 *   关键：先 fd_install 读端再 fd_alloc 写端，避免两调用返回同一 fd
 *
 * sys_kill: 向指定进程发送信号
 *   遍历 proc_list 找到目标进程
 *   设置 sig_pending 位，若进程在睡眠则强制唤醒（设为 RUNNABLE + 入队）
 *
 * sys_sigaction: 注册信号处理函数
 *   保存原有 handler 指针，设置新 handler
 *   SIGKILL 不可被捕获，返回 -EINVAL
 *
 * sys_sigreturn: 从信号处理函数返回
 *   恢复保存的 saved_tf 到 trapframe，清除 in_signal_handler 标志
 */
#include <syscall/syscall.h>
#include <task/proc.h>
#include <task/sched.h>
#include <mm/kalloc.h>
#include <misc/string.h>
#include <misc/errno.h>
#include <fs/vfs.h>
#include <fs/fd_table.h>
#include <fs/file.h>
#include <sync/spinlock.h>
#include <ipc/pipe.h>
#include <ipc/signal.h>

int64_t sys_pipe2(void)
{
	struct proc *p = thiscpu()->proc;

	int flags = arg_int(1);

	struct pipe *pi = pipe_alloc(flags);
	if (!pi)
		return -ENOMEM;

	struct file *rf = file_alloc();
	struct file *wf = file_alloc();
	if (!rf || !wf) {
		if (rf)
			file_put(rf);
		if (wf)
			file_put(wf);
		kfree(pi);
		return -ENOMEM;
	}

	static struct file_operations pipe_read_fops = {
		.read = pipe_read,
		.release = pipe_release,
	};
	static struct file_operations pipe_write_fops = {
		.write = pipe_write,
		.release = pipe_release,
	};

	rf->f_op = &pipe_read_fops;
	rf->f_private = pi;
	rf->f_mode = O_RDONLY;
	wf->f_op = &pipe_write_fops;
	wf->f_private = pi;
	wf->f_mode = O_WRONLY;

	pi->nreaders = 1;
	pi->nwriters = 1;
	pi->nref = 2;

	int rfd = fd_alloc(p->fd_table);
	if (rfd < 0) {
		file_put(rf);
		file_put(wf);
		kfree(pi);
		return -EMFILE;
	}
	fd_install(p->fd_table, rfd, rf);

	int wfd = fd_alloc(p->fd_table);
	if (wfd < 0) {
		fd_free(p->fd_table, rfd);
		file_put(wf);
		kfree(pi);
		return -EMFILE;
	}
	fd_install(p->fd_table, wfd, wf);

	int fds[2] = { rfd, wfd };
	int ret = store_data(0, fds, sizeof(fds));
	if (ret < 0) {
		fd_free(p->fd_table, rfd);
		fd_free(p->fd_table, wfd);
	}
	return ret;
}

int64_t sys_kill(void)
{
	int pid = arg_pid(0);
	int sig = arg_int(1);

	if (sig < 0 || sig >= NSIG)
		return -EINVAL;

	spinlock_acquire(&proc_list_lock);
	struct proc *target;
	list_for_each_entry(target, &proc_list, proc_list)
	{
		if (target->pid == pid) {
			target->sig_pending |= (1ULL << sig);
			spinlock_acquire(&target->lock);
			if (target->state == PROC_SLEEPING) {
				target->state = PROC_RUNNABLE;
				enqueue_proc(r_tp(), target);
			}
			spinlock_release(&target->lock);
			spinlock_release(&proc_list_lock);
			return 0;
		}
	}
	spinlock_release(&proc_list_lock);
	return -ESRCH;
}

int64_t sys_rt_sigaction(void)
{
	int sig = arg_int(0);
	uintptr_t handler_va = arg_ptr(1);

	if (sig < 0 || sig >= NSIG)
		return -EINVAL;
	if (sig == SIGKILL)
		return -EINVAL;

	struct proc *p = thiscpu()->proc;
	void (*old)(int) = p->sighandlers[sig];
	p->sighandlers[sig] = (void (*)(int))handler_va;
	return (int64_t)(uintptr_t)old;
}

int64_t sys_rt_sigreturn(void)
{
	struct proc *p = thiscpu()->proc;
	if (!p->in_signal_handler)
		return -EINVAL;
	memcpy(p->tf, &p->saved_tf, sizeof(struct trapframe));
	p->in_signal_handler = false;
	return p->tf->a0;
}