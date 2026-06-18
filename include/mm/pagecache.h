#pragma once

#include <misc/list.h>
#include <sync/spinlock.h>

struct inode;
struct address_space;

/* One cached page */
struct page_cache_entry {
	struct list_head list;      /* linked in address_space's page list */
	struct inode *inode;        /* owning inode */
	uintptr_t offset;           /* file offset (page-aligned) */
	void *data;                 /* page data (PAGE_SIZE bytes) */
	int refs;                   /* reference count */
	bool dirty;                 /* needs writeback */
	bool uptodate;              /* data loaded from backing store */
};

void page_cache_init(void);
struct page_cache_entry *page_cache_get(struct inode *inode, uintptr_t offset);
void page_cache_put(struct page_cache_entry *pce);
int  page_cache_sync(struct inode *inode);
void page_cache_mark_dirty(struct page_cache_entry *pce);
