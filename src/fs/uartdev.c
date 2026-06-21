/* UART character device — provides stdin/stdout/stderr backing via VFS.
 *
 * The file's f_inode is NULL so file_read()/file_write() skip the VFS layer
 * and call f_op->read/f_op->write directly (see src/fs/file.c:136).
 */
#include <fs/uartdev.h>
#include <hal/uart.h>
#include <sync/spinlock.h>
#include <mm/kalloc.h>

static int uartdev_open(struct inode *inode, struct file *file)
{
	(void)inode;
	(void)file;
	return 0;
}

static int uartdev_release(struct inode *inode, struct file *file)
{
	(void)inode;
	(void)file;
	return 0;
}

/* Non-blocking single-char read from the UART ring buffer.
 * Returns 0 (EOF) when the buffer is empty. */
static ssize_t uartdev_read(struct file *file, void *buf, size_t count,
			    loff_t *pos)
{
	(void)file;
	(void)pos;
	if (count == 0)
		return 0;

	spinlock_acquire(&uart_lock);
	if (uart_rbuf.head == uart_rbuf.tail) {
		spinlock_release(&uart_lock);
		return 0; /* no data available */
	}
	char c = uart_rbuf.buf[uart_rbuf.tail];
	uart_rbuf.tail = (uart_rbuf.tail + 1) % UART_RBUF_SIZE;
	spinlock_release(&uart_lock);

	*(char *)buf = c;
	return 1;
}

/* Write bytes directly to the UART transmitter. */
static ssize_t uartdev_write(struct file *file, const void *buf, size_t count,
			     loff_t *pos)
{
	(void)file;
	(void)pos;
	const char *p = buf;
	for (size_t i = 0; i < count; i++)
		uart_putchar(p[i]);
	return count;
}

static struct file_operations uart_fops = {
	.open    = uartdev_open,
	.release = uartdev_release,
	.read    = uartdev_read,
	.write   = uartdev_write,
};

struct file *uartdev_alloc_file(int flags)
{
	struct file *f = file_alloc();
	if (!f)
		return NULL;

	f->f_inode  = NULL;
	f->f_dentry = NULL;
	f->f_op     = &uart_fops;
	f->f_flags  = flags;
	f->f_mode   = 0; /* not a regular file or directory */

	/* call open() so the VFS open path is exercised */
	if (f->f_op && f->f_op->open) {
		if (f->f_op->open(NULL, f) < 0) {
			file_free(f);
			return NULL;
		}
	}

	return f;
}
