#include <mm/pagecache.h>
#include <mm/kalloc.h>
#include <fs/file.h>
#include <fs/inode.h>
#include <config.h>
#include <misc/log.h>

void page_cache_init(void)
{
	/* global init if needed */
	infof("page cache initialized");
}

/* Find or create a cached page for inode at offset */
struct page_cache_entry *page_cache_get(struct inode *inode, uintptr_t offset)
{
	if (!inode || !inode->i_mapping)
		return NULL;

	struct address_space *mapping = inode->i_mapping;
	uintptr_t page_off = offset & ~(PAGE_SIZE - 1);

	spinlock_acquire(&mapping->lock);

	/* Look for existing entry */
	struct list_head *pos;
	list_for_each(pos, &mapping->pages) {
		struct page_cache_entry *pce = list_entry(pos, struct page_cache_entry, list);
		if (pce->inode == inode && pce->offset == page_off) {
			pce->refs++;
			spinlock_release(&mapping->lock);
			return pce;
		}
	}

	/* Not found: allocate new entry */
	struct page_cache_entry *pce = kzalloc(sizeof(*pce));
	if (!pce) {
		spinlock_release(&mapping->lock);
		return NULL;
	}

	pce->data = kzalloc_page();
	if (!pce->data) {
		kfree(pce);
		spinlock_release(&mapping->lock);
		return NULL;
	}

	pce->inode = inode;
	pce->offset = page_off;
	pce->refs = 1;
	pce->dirty = false;
	pce->uptodate = false;
	list_add_tail(&pce->list, &mapping->pages);
	spinlock_release(&mapping->lock);
	return pce;
}

void page_cache_put(struct page_cache_entry *pce)
{
	if (!pce)
		return;
	struct address_space *mapping = pce->inode->i_mapping;
	if (!mapping)
		return;
	spinlock_acquire(&mapping->lock);
	pce->refs--;
	if (pce->refs == 0) {
		list_del(&pce->list);
		kfree_page(pce->data);
		kfree(pce);
	}
	spinlock_release(&mapping->lock);
}

void page_cache_mark_dirty(struct page_cache_entry *pce)
{
	if (pce)
		pce->dirty = true;
}

int page_cache_sync(struct inode *inode)
{
	if (!inode || !inode->i_mapping)
		return -1;
	struct address_space *mapping = inode->i_mapping;
	int count = 0;

	spinlock_acquire(&mapping->lock);
	struct list_head *pos, *n;
	list_for_each_safe(pos, n, &mapping->pages) {
		struct page_cache_entry *pce = list_entry(pos, struct page_cache_entry, list);
		if (pce->dirty && pce->inode == inode) {
			/* Write back through inode's write method */
			if (inode->i_fop && inode->i_fop->write) {
				spinlock_release(&mapping->lock);
				struct file tmp = { .f_inode = inode, .f_op = inode->i_fop, .f_pos = pce->offset };
				inode->i_fop->write(&tmp, pce->data, PAGE_SIZE, &tmp.f_pos);
				spinlock_acquire(&mapping->lock);
				pce->dirty = false;
				count++;
			}
		}
	}
	spinlock_release(&mapping->lock);
	return count;
}
