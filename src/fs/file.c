#include <fs/file.h>
#include <fs/inode.h>
#include <fs/dentry.h>
#include <misc/log.h>
#include <misc/errno.h>
#include <misc/complier.h>
#include <misc/string.h>
#include <mm/slab.h>
#include <mm/kalloc.h>
#include <mm/pagecache.h>
#include <sync/spinlock.h>
#include <config.h>

static struct kmem_cache file_cache;

static struct {
	struct list_head file_list;
	spinlock_t lock;
	u32 count;
} file_state;

void file_init(void)
{
	if (kmem_cache_init(&file_cache, "file", sizeof(struct file), false) !=
	    0) {
		panic("file_init: failed to create cache");
	}

	INIT_LIST_HEAD(&file_state.file_list);
	file_state.lock = SPINLOCK_INITIALIZER("file");
	file_state.count = 0;

	infof("file initialized");
}

struct file *file_alloc(void)
{
	struct file *file = kzalloc(sizeof(struct file));
	if (!file) {
		return PTR(ENOMEM);
	}

	file->f_refcnt = 1;
	file->f_lock = SPINLOCK_INITIALIZER("file");
	INIT_LIST_HEAD(&file->f_list);

	spinlock_acquire(&file_state.lock);
	list_add(&file->f_list, &file_state.file_list);
	file_state.count++;
	spinlock_release(&file_state.lock);

	return file;
}

void file_free(struct file *file)
{
	if (!file) {
		return;
	}

	spinlock_acquire(&file_state.lock);
	list_del(&file->f_list);
	file_state.count--;
	spinlock_release(&file_state.lock);

	kmem_cache_free(file);
}

struct file *file_open(struct dentry *dentry, u32 flags)
{
	struct file *file = file_alloc();
	if (IS_ERR(file)) {
		return file;
	}

	file->f_dentry = dentry;
	file->f_inode = dentry->d_inode;
	file->f_flags = flags;
	file->f_op = dentry->d_inode->i_fop;

	if (S_ISDIR(dentry->d_inode->i_mode)) {
		file->f_mode = S_IFDIR;
	} else if (S_ISREG(dentry->d_inode->i_mode)) {
		file->f_mode = S_IFREG;
	}

	dentry_get(dentry);

	if (file->f_op && file->f_op->open) {
		int ret = file->f_op->open(dentry->d_inode, file);
		if (ret < 0) {
			dentry_put(dentry);
			file_free(file);
			return PTR((long)ret);
		}
	}

	return file;
}

int file_close(struct file *file)
{
	if (!file) {
		return -EINVAL;
	}

	spinlock_acquire(&file->f_lock);
	file->f_refcnt--;

	if (file->f_refcnt == 0) {
		spinlock_release(&file->f_lock);

		if (file->f_op && file->f_op->release) {
			file->f_op->release(file->f_inode, file);
		}

		if (file->f_dentry) {
			dentry_put(file->f_dentry);
		}

		file_free(file);
		return 0;
	}

	spinlock_release(&file->f_lock);
	return 0;
}

ssize_t file_read(struct file *file, void *buf, size_t count)
{
	if (!file || !buf || count == 0) {
		return -EINVAL;
	}

	if (!file->f_op || !file->f_op->read) {
		return -ENOSYS;
	}

	if (!file->f_inode) {
		return file->f_op->read(file, buf, count, &file->f_pos);
	}

	if ((file->f_flags & O_ACCMODE) == O_WRONLY) {
		return -EACCES;
	}

	if (S_ISDIR(file->f_inode->i_mode)) {
		return -EISDIR;
	}

	struct inode *inode = file->f_inode;
	size_t total = 0;

	/* Snapshot f_pos under lock, then release before I/O */
	spinlock_acquire(&file->f_lock);
	loff_t pos = file->f_pos;
	spinlock_release(&file->f_lock);

	while (total < count && pos < inode->i_size) {
		uintptr_t page_off = pos & ~(PAGE_SIZE - 1);
		size_t page_pos = pos & (PAGE_SIZE - 1);
		size_t chunk = PAGE_SIZE - page_pos;
		if (chunk > count - total)
			chunk = count - total;
		if (pos + chunk > inode->i_size)
			chunk = inode->i_size - pos;

		struct page_cache_entry *pce = page_cache_get(inode, page_off);
		if (!pce)
			return total > 0 ? (ssize_t)total : -ENOMEM;

		/* Populate page from backing store if not yet up to date */
		if (!pce->uptodate) {
			loff_t read_pos = page_off;
			ssize_t ret = file->f_op->read(file, pce->data,
						       PAGE_SIZE, &read_pos);
			if (ret < 0) {
				page_cache_put(pce);
				return total > 0 ? (ssize_t)total : ret;
			}
			pce->uptodate = true;
		}

		memcpy((u8 *)buf + total, (u8 *)pce->data + page_pos, chunk);
		page_cache_put(pce);
		total += chunk;
		pos += chunk;
	}

	/* Commit updated position */
	spinlock_acquire(&file->f_lock);
	file->f_pos = pos;
	spinlock_release(&file->f_lock);

	return (ssize_t)total;
}

ssize_t file_write(struct file *file, const void *buf, size_t count)
{
	if (!file || !buf || count == 0) {
		return -EINVAL;
	}

	if (!file->f_op || !file->f_op->write) {
		return -ENOSYS;
	}

	if (!file->f_inode) {
		return file->f_op->write(file, buf, count, &file->f_pos);
	}

	if ((file->f_flags & O_ACCMODE) == O_RDONLY) {
		return -EACCES;
	}

	if (S_ISDIR(file->f_inode->i_mode)) {
		return -EISDIR;
	}

	struct inode *inode = file->f_inode;
	size_t total = 0;

	/* Snapshot f_pos under lock, then release before I/O */
	spinlock_acquire(&file->f_lock);
	loff_t pos = file->f_pos;
	if (file->f_flags & O_APPEND) {
		pos = inode->i_size;
	}
	spinlock_release(&file->f_lock);

	while (total < count) {
		uintptr_t page_off = pos & ~(PAGE_SIZE - 1);
		size_t page_pos = pos & (PAGE_SIZE - 1);
		size_t chunk = PAGE_SIZE - page_pos;
		if (chunk > count - total)
			chunk = count - total;

		struct page_cache_entry *pce = page_cache_get(inode, page_off);
		if (!pce)
			return total > 0 ? (ssize_t)total : -ENOMEM;

		/* Read-modify-write for partial pages: populate
		 * surrounding data from backing store first.
		 * Full-page overwrites can skip this as all bytes
		 * will be replaced.
		 */
		if (!pce->uptodate && chunk < PAGE_SIZE &&
		    file->f_op->read) {
			loff_t read_pos = page_off;
			file->f_op->read(file, pce->data, PAGE_SIZE,
					 &read_pos);
			pce->uptodate = true;
		}

		memcpy((u8 *)pce->data + page_pos, (const u8 *)buf + total,
		       chunk);
		pce->uptodate = true;
		page_cache_mark_dirty(pce);
		page_cache_put(pce);
		total += chunk;
		pos += chunk;
	}

	/* Commit updated position and inode size */
	spinlock_acquire(&file->f_lock);
	file->f_pos = pos;
	if (pos > inode->i_size)
		inode->i_size = pos;
	spinlock_release(&file->f_lock);

	return (ssize_t)total;
}

loff_t file_lseek(struct file *file, loff_t offset, int whence)
{
	if (!file) {
		return -EINVAL;
	}

	if (!file->f_inode) {
		return -ENOENT;
	}

	if (S_ISDIR(file->f_inode->i_mode)) {
		return -EISDIR;
	}

	spinlock_acquire(&file->f_lock);

	loff_t new_pos;
	switch (whence) {
	case SEEK_SET:
		new_pos = offset;
		break;
	case SEEK_CUR:
		new_pos = file->f_pos + offset;
		break;
	case SEEK_END:
		new_pos = file->f_inode->i_size + offset;
		break;
	default:
		spinlock_release(&file->f_lock);
		return -EINVAL;
	}

	if (new_pos < 0) {
		spinlock_release(&file->f_lock);
		return -EINVAL;
	}

	if (file->f_op && file->f_op->llseek) {
		new_pos = file->f_op->llseek(file, offset, whence);
		if (new_pos < 0) {
			spinlock_release(&file->f_lock);
			return new_pos;
		}
	}

	file->f_pos = new_pos;
	spinlock_release(&file->f_lock);
	return new_pos;
}

void file_get(struct file *file)
{
	if (!file) {
		return;
	}

	spinlock_acquire(&file->f_lock);
	file->f_refcnt++;
	spinlock_release(&file->f_lock);
}

void file_put(struct file *file)
{
	if (!file) {
		return;
	}

	spinlock_acquire(&file->f_lock);
	file->f_refcnt--;

	if (file->f_refcnt == 0) {
		spinlock_release(&file->f_lock);

		if (file->f_op && file->f_op->release)
			file->f_op->release(file->f_inode, file);

		if (file->f_dentry)
			dentry_put(file->f_dentry);

		file_free(file);
		return;
	}

	spinlock_release(&file->f_lock);
}