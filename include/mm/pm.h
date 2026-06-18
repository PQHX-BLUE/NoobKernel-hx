#pragma once

#include <misc/stdint.h>

#define PM_BUDDY 0x01
#define PM_SLAB 0x02
#define PM_STATIC 0x04 // 静态内存，不参与分配回收

struct page {
	u32 refs;
	u16 flags;
	u8 order;
	void *private;
};

static inline void page_ref_inc(struct page *p)
{
	__atomic_fetch_add(&p->refs, 1, __ATOMIC_RELAXED);
}

static inline int page_ref_dec(struct page *p)
{
	return __atomic_fetch_sub(&p->refs, 1, __ATOMIC_RELAXED) - 1;
}

static inline int page_ref_count(struct page *p)
{
	return __atomic_load_n(&p->refs, __ATOMIC_RELAXED);
}

int pm_init();
void print_pm_layout();
struct page *addr2page(void *addr);
void *page2addr(struct page *page);
size_t get_free_pages_num();
