#include <mm/buddy.h>
#include <misc/list.h>
#include <misc/math.h>
#include <mm/kalloc.h>
#include <mm/early.h>
#include <misc/errno.h>
#include <mm/pm.h>
#include <mm/layout.h>
#include <misc/log.h>
#include <misc/complier.h>
#include <sync/spinlock.h>
#include <misc/string.h>

extern bool kalloc_inited;

bool buddy_inited = false;
size_t buddy_free_pages = 0;

#if 1
#define buddy_log(fmt, ...) debugf("buddy: " fmt, ##__VA_ARGS__)
#else
#define buddy_log(fmt, ...) dummy(0, ##__VA_ARGS__)
#endif

struct mem_block {
	void *start;
	struct list_head list;
};

static struct list_head buddy_free_list[BUDDY_MAX_ORDER + 1];
static spinlock_t lock = SPINLOCK_INITIALIZER("buddy");
static int buddy_lock_nesting; /* lockdep-style reentrancy guard */
void *watched_tf_pa; /* set by kthread.c to track parent trapframe */
u32 watched_tf_cksum;

static void tf_overlap_check(void *addr, size_t sz, const char *who) {
	if (!watched_tf_pa) return;
	uintptr_t a = (uintptr_t)addr, t = (uintptr_t)watched_tf_pa;
	if (a < t + PAGE_SIZE && a + sz > t)
		panic("%s: %p-%p overlaps TRAPFRAME %p!",
		      who, addr, a + sz, watched_tf_pa);
}

/* panic if nesting exceeds reasonable depth (pre-alloc chains) */
static void buddy_nesting_enter(void) {
	buddy_lock_nesting++;
	if (buddy_lock_nesting > 5)
		panic("buddy: too deep nesting=%d (infinite recursion?)",
		      buddy_lock_nesting);
}
#define buddy_nesting_leave() (buddy_lock_nesting--)

#define BUDDY_POISON 0xAA  /* poison byte for freed pages */

static inline u8 size2order(size_t size)
{
	return (u8)(log2_ceil(size) - PAGE_SHIFT);
}

static inline void *get_buddy_addr(void *addr, u8 order)
{
	return (void *)((uintptr_t)addr ^ (PAGE_SIZE << order));
}

static struct mem_block *alloc_mem_block()
{
	if (likely(kalloc_inited)) {
		return kmalloc(sizeof(struct mem_block));
	}
	return early_alloc(sizeof(struct mem_block));
}

static void free_mem_block(struct mem_block *ptr)
{
	if (unlikely(is_early_mem(ptr))) {
		(void)ptr;
		return;
	}
	kfree(ptr);
}

int buddy_init()
{
	/* BUDDY_SYSTEM_BASE must be aligned to BUDDY_BLOB_SIZE */
	if (BUDDY_SYSTEM_BASE & (BUDDY_BLOB_SIZE - 1))
		panic("buddy_init: BUDDY_SYSTEM_BASE %p not aligned",
		      (void *)BUDDY_SYSTEM_BASE);
	for (int i = 0; i <= BUDDY_MAX_ORDER; i++) {
		INIT_LIST_HEAD(&buddy_free_list[i]);
	}
	for (uintptr_t p = BUDDY_SYSTEM_BASE; p < BUDDY_SYSTEM_END;
	     p += BUDDY_BLOB_SIZE) {
		struct page *pg = addr2page((void *)p);
		if (pg == NULL) {
			return -EINVAL;
		}
		struct mem_block *t = alloc_mem_block();
		if (t == NULL)
			panic("no enough early heap memory for buddy init");
		t->start = (void *)p;
		pg->private = t;
		pg->order = BUDDY_MAX_ORDER;
		buddy_free_pages += (1 << BUDDY_MAX_ORDER);
		list_add_tail(&t->list, &buddy_free_list[BUDDY_MAX_ORDER]);
	}
	buddy_inited = true;
	return 0;
};

static void merge_blocks(u8 order)
{
	struct list_head *p = NULL, *n;
	for (u8 i = 0; i < order; i++) {
		if (list_empty(&buddy_free_list[i]))
			continue;

		// 这一层时间复杂度大概为O(nlogn)，可以优化成O(n)
		while (p != &buddy_free_list[i]) {
			struct mem_block *block, *buddy_block = NULL;
			struct page *page, *buddy_page;
			list_for_each_safe(p, n, &buddy_free_list[i])
			{
				block = list_entry(p, struct mem_block, list);
				page = addr2page(block->start);
				buddy_page = addr2page(
				    get_buddy_addr(block->start, page->order));
				/*
				 * Strict validation before merging buddy:
				 * 1. Must be PM_BUDDY (not stolen by slab)
				 * 2. Must still be in free list (private != NULL)
				 * 3. Order must match exactly
				 */
				if (!(buddy_page->flags & PM_BUDDY) ||
				    (buddy_page->flags & PM_SLAB))
					panic("merge_blocks: buddy %p "
					      "bad flags=0x%x",
					      get_buddy_addr(block->start, i),
					      buddy_page->flags);
				if (buddy_page->private == NULL ||
				    buddy_page->order != i)
					continue;
				buddy_block = buddy_page->private;
				break;
			}
			if (buddy_block != NULL) {
				list_del(&block->list);
				list_del(&buddy_block->list);
				if ((uintptr_t)block->start >
				    (uintptr_t)buddy_block->start) {
					free_mem_block(block);
					page->private = NULL;
					page->order = BUDDY_MAX_ORDER + 1;
					buddy_page->order++;
					list_add(&buddy_block->list,
						 &buddy_free_list[buddy_page
								      ->order]);
				} else {
					free_mem_block(buddy_block);
					buddy_page->private = NULL;
					buddy_page->order = BUDDY_MAX_ORDER + 1;
					page->order++;
					list_add(&block->list,
						 &buddy_free_list[page->order]);
				}
				/* restart scan: p may point to deleted node */
				p = &buddy_free_list[i];
			}
		}
	}
}

/*
 * split_blocks: split a higher-order block to satisfy target_order.
 * @prealloc: array of pre-allocated mem_blocks (one per split level).
 *   Must have at least (source_order - target_order) entries.
 *   Pre-allocated OUTSIDE buddy lock to avoid reentrant kmalloc.
 */
static void split_blocks(u8 target_order, struct mem_block **prealloc,
			 int npre)
{
	u8 source_order = target_order + 1;
	while (source_order <= BUDDY_MAX_ORDER &&
	       list_empty(&buddy_free_list[source_order])) {
		source_order++;
	}

	if (source_order > BUDDY_MAX_ORDER)
		return;

	int pi = 0; /* prealloc index */

	for (u8 order = source_order; order > target_order; order--) {
		struct mem_block *block = list_first_entry(
		    &buddy_free_list[order], struct mem_block, list);
		struct page *page = addr2page(block->start);

		if (page->order != order)
			panic("split_blocks: page->order=%u != list order=%u",
			      page->order, order);

		list_del(&block->list);

		u8 new_order = order - 1;
		struct mem_block *buddy_block = prealloc[pi++];

		page->order = new_order;
		buddy_block->start = get_buddy_addr(block->start, new_order);

		struct page *buddy_page = addr2page(buddy_block->start);
		buddy_page->order = new_order;
		buddy_page->private = buddy_block;

		list_add_tail(&block->list, &buddy_free_list[new_order]);
		list_add_tail(&buddy_block->list, &buddy_free_list[new_order]);
	}
}

static void *buddy_alloc_inner(u8 order)
{
	void *addr = NULL;
	struct mem_block *block =
	    list_first_entry(&buddy_free_list[order], struct mem_block, list);
	struct page *page = addr2page(block->start);
	if (page->order != order)
		panic("buddy order broken, expected: %u, actual: %u", order,
		      page->order);

	/* Debug: page must not be owned by slab */
	if (page->flags & PM_SLAB)
		panic("buddy_alloc: double-alloc! page %p already PM_SLAB",
		      block->start);

	/*
	 * Full-block validation: every page in this block must be
	 * in free-list state.  If any page has private==NULL (appears
	 * allocated) or PM_SLAB (stolen), the buddy bookkeeping
	 * has a critical overlap error.
	 */
	for (u32 j = 0; j < (1U << order); j++) {
		void *pa = (u8 *)block->start + j * PAGE_SIZE;
		struct page *pg = addr2page(pa);
		if (pg->flags & PM_SLAB)
			panic("buddy_alloc: page %p in block %p "
			      "is PM_SLAB! (double-alloc)",
			      pa, block->start);
		/* For order-0: private must be non-NULL (page was freed).
		 * private==NULL means the page is still allocated, yet
		 * it appeared in the free list -- bookkeeping error. */
		if (order == 0 && pg->private == NULL)
			panic("buddy_alloc: order-0 page %p appears allocated! "
			      "private=NULL flags=0x%x",
			      pa, pg->flags);
	}

	page->private = NULL;
	page->flags |= PM_BUDDY;
	page->refs = 1;
	addr = block->start;
	list_del(&block->list);
	free_mem_block(block);
	buddy_free_pages -= (1 << order);
	tf_overlap_check(addr, PAGE_SIZE << order, "buddy_alloc");
	buddy_log("allocated %p - %p (order %u, free %zu pages)",
		  addr, addr + (PAGE_SIZE << order), order, buddy_free_pages);
	return addr;
}

static void *buddy_alloc_nolock(size_t size)
{
	u8 order = size2order(size);

	/* fast path: exact order available */
	if (!list_empty(&buddy_free_list[order])) {
		buddy_nesting_enter();
		void *r = buddy_alloc_inner(order);
		buddy_nesting_leave();
		return r;
	}

	/*
	 * merge_blocks only frees mem_blocks (kfree → slab, safe
	 * inside lock).  Guard against unexpected reentrancy.
	 */
	buddy_nesting_enter();
	merge_blocks(order);
	buddy_nesting_leave();
	if (!list_empty(&buddy_free_list[order])) {
		buddy_nesting_enter();
		void *r = buddy_alloc_inner(order);
		buddy_nesting_leave();
		return r;
	}

	/*
	 * Slow path: pre-allocate mem_blocks.  This may trigger
	 * nested buddy_alloc via kmalloc → slab expansion — safe
	 * because we haven't started manipulating lists yet.
	 * Defer nesting guard until split_blocks.
	 */
	int need = BUDDY_MAX_ORDER - order;
	struct mem_block *pre[12];
	for (int i = 0; i < need; i++) {
		pre[i] = alloc_mem_block();
		if (!pre[i])
			panic("buddy: OOM pre-alloc for split");
	}

	/*
	 * Now inside critical section: split_blocks must not
	 * trigger any nested allocation.
	 */
	buddy_nesting_enter();
	split_blocks(order, pre, need);
	buddy_nesting_leave();

	if (!list_empty(&buddy_free_list[order])) {
		buddy_nesting_enter();
		void *r = buddy_alloc_inner(order);
		buddy_nesting_leave();
		return r;
	}

	return NULL;
}

void *buddy_alloc(size_t size)
{
	if (size < PAGE_SIZE || size > BUDDY_BLOB_SIZE) {
		errorf("buddy_alloc: invalid size %u", size);
		return NULL;
	}
	buddy_log("allocating size: %zu", size);
	if (spinlock_holding(&lock))
		return buddy_alloc_nolock(size);
	spinlock_acquire(&lock);
	void *addr = buddy_alloc_nolock(size);
	spinlock_release(&lock);
	return addr;
}

void *buddy_alloc_page(void)
{
	void *addr = buddy_alloc(PAGE_SIZE);
	if (addr)
		memset(addr, 0, PAGE_SIZE);
	tf_overlap_check(addr, PAGE_SIZE, "alloc_page"); return addr;
}

void buddy_free_page(void *addr)
{
	if (!addr)
		return;
	buddy_free(addr);
}

void buddy_free(void *addr)
{
	struct page *page = addr2page(addr);

	/*
	 * Track the parent (pid=2) trapframe — the most common
	 * victim of double-allocation.  If we ever free it, panic.
	 */
	extern void *watched_tf_pa;
	if (addr == watched_tf_pa)
		panic("buddy_free: FREEING TRAPFRAME %p!", addr);

	/* Must be a PM_BUDDY page, not slab or unknown */
	if (!(page->flags & PM_BUDDY))
		panic("buddy_free: not PM_BUDDY at %p! flags=0x%x",
		      addr, page->flags);

	/* Must not free a slab page through buddy */
	if (page->flags & PM_SLAB)
		panic("buddy_free: PM_SLAB at %p!", addr);

	/* Double-free detection: page already in buddy free list */
	if (page->private != NULL)
		panic("buddy_free: double-free at %p! "
		      "order=%u flags=0x%x private=%p",
		      addr, page->order, page->flags, page->private);

	/* COW refcounting: if still shared, just decrement */
	if (page->refs > 1) {
		page->refs--;
		return;
	}
	page->refs = 0;

	/* Allocate mem_block OUTSIDE lock to avoid reentrancy */
	struct mem_block *block = alloc_mem_block();
	if (block == NULL)
		panic("OOM during buddy free");

	buddy_log("freed %p - %p (order %u, free %zu pages)",
		  addr, addr + (PAGE_SIZE << page->order),
		  page->order, buddy_free_pages + (1 << page->order));
	block->start = addr;
	page->private = block;
	page->flags |= PM_BUDDY;
	spinlock_acquire(&lock);
	buddy_free_pages += (1 << page->order);
	list_add(&block->list, &buddy_free_list[page->order]);
	spinlock_release(&lock);
}

void buddy_print_free_list(u8 order)
{
	const int colors[] = {92, 95, 96};
	const int n = ARRAY_SIZE(colors);
	if (order > BUDDY_MAX_ORDER)
		return;
	printf("\x1b[%dmfree_list[%u]:", order % n, order);
	if (list_empty(&buddy_free_list[order])) {
		printf(" empty\x1b[0m\n");
		return;
	}
	struct list_head *p;
	int i = 0;
	list_for_each(p, &buddy_free_list[order])
	{
		if (i % 8 == 0)
			printf("\n");
		printf("%p ", list_entry(p, struct mem_block, list)->start);
		i++;
	}
	printf("\x1b[0m\n");
}

void buddy_test(void)
{
	for (int order = 0; order < 12; order++) {
		void *addr[20];
		for (int i = 0; i < 20; i++) {
			addr[i] = buddy_alloc(PAGE_SIZE << order);
			if (addr[i] == NULL) {
				infof(
				    "%d: Failed to allocate block of order %d",
				    i, order);
			} else {
				infof("%d: Allocated block of order %d at "
				      "address %p",
				      i, order, addr[i]);
			}
		}
		for (int i = 0; i < 20; i++) {
			if (addr[i] != NULL) {
				buddy_free(addr[i]);
				infof("%d: Freed block at address %p", i,
				      addr[i]);
			}
		}
	}
}