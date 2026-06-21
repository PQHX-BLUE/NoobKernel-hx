#include <ipc/pipe.h>
#include <task/sched.h>
#include <task/proc.h>
#include <misc/errno.h>
#include <mm/kalloc.h>
#include <misc/string.h>

struct pipe *pipe_alloc(void)
{
	struct pipe *pi = kzalloc(sizeof(*pi));
	if (!pi)
		return NULL;
	pi->lock = SPINLOCK_INITIALIZER("pipe");
	pi->rchan = &pi->rpos;
	pi->wchan = &pi->wpos;
	return pi;
}

ssize_t pipe_read(struct file *file, void *buf, size_t count, loff_t *pos)
{
	struct pipe *pi = file->f_private;
	spinlock_acquire(&pi->lock);

	while (pi->rpos == pi->wpos) {
		if (pi->nwriters == 0) {
			spinlock_release(&pi->lock);
			return 0;
		}
		if (file && (file->f_flags & O_NONBLOCK)) {
			spinlock_release(&pi->lock);
			return -EAGAIN;
		}
		sleep(pi->rchan, &pi->lock);
		if (thiscpu()->proc->sig_pending)
			break;
	}

	if (pi->rpos == pi->wpos) {
		spinlock_release(&pi->lock);
		if (thiscpu()->proc->sig_pending)
			return -EINTR;
		return 0;
	}

	u32 avail = pi->wpos - pi->rpos;
	size_t n = count < avail ? count : avail;
	for (size_t i = 0; i < n; i++)
		((char *)buf)[i] = pi->buf[(pi->rpos + i) % PIPE_SIZE];
	pi->rpos += n;
	wakeup(pi->wchan);

	spinlock_release(&pi->lock);
	return n;
}

ssize_t pipe_write(struct file *file, const void *buf, size_t count,
		   loff_t *pos)
{
	struct pipe *pi = file->f_private;
	spinlock_acquire(&pi->lock);

	for (size_t i = 0; i < count; i++) {
		while (pi->wpos - pi->rpos == PIPE_SIZE) {
			if (pi->nreaders == 0) {
				spinlock_release(&pi->lock);
				return -EPIPE;
			}
			if (file && (file->f_flags & O_NONBLOCK)) {
				spinlock_release(&pi->lock);
				return -EAGAIN;
			}
			sleep(pi->wchan, &pi->lock);
		}
		pi->buf[pi->wpos % PIPE_SIZE] = ((const char *)buf)[i];
		pi->wpos++;
	}

	wakeup(pi->rchan);
	spinlock_release(&pi->lock);
	return count;
}

int pipe_release(struct inode *inode, struct file *file)
{
	struct pipe *pi = file->f_private;
	spinlock_acquire(&pi->lock);

	if (file->f_mode & O_WRONLY) {
		pi->nwriters--;
		wakeup(pi->rchan);
	}
	if (file->f_mode & O_RDONLY) {
		pi->nreaders--;
		wakeup(pi->wchan);
	}

	pi->nref--;
	if (pi->nref == 0) {
		spinlock_release(&pi->lock);
		kfree(pi);
		return 0;
	}

	spinlock_release(&pi->lock);
	return 0;
}
