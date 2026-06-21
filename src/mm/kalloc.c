#include <misc/stdbool.h>
#include <misc/align.h>
#include <mm/kalloc.h>
#include <mm/pm.h>
#include <mm/slab.h>
#include <mm/buddy.h>
#include <mm/early.h>
#include <hal/riscv.h>
#include <misc/string.h>
#include <misc/printf.h>
#include <misc/errno.h>
#include <misc/complier.h>
#include <misc/log.h>

bool kalloc_inited = false;

const size_t MEM_OBJ_SIZES[] = {8,   16,   24,	 32,   48,   64,
				96,  128,  192,	 256,  384,  512,
				768, 1024, 1536, 2048, 3072, 4096};
#define KALLOC_MEM_POOL_NUM ARRAY_SIZE(MEM_OBJ_SIZES)
#define KALLOC_MAX_MEM_OBJ_SIZE MEM_OBJ_SIZES[KALLOC_MEM_POOL_NUM - 1]
static struct kmem_cache kalloc_mem_pool[KALLOC_MEM_POOL_NUM][CPU_NUM];

static int size2index(size_t size)
{
	int i = 0;
	for (; i < KALLOC_MEM_POOL_NUM - 1; i++) {
		if (size <= MEM_OBJ_SIZES[i])
			break;
	}
	return i;
}

void kalloc_init()
{
	for (int i = 0; i < CPU_NUM; i++) {
		for (int j = 0; j < KALLOC_MEM_POOL_NUM; j++) {
			char *name = early_alloc(24);
			snprintf(name, 24, "kmalloc-%zu<%d>", MEM_OBJ_SIZES[j],
				 i);
			kmem_cache_init(&kalloc_mem_pool[j][i], name,
					MEM_OBJ_SIZES[j], true);
		}
	}
	kalloc_inited = true;
}

void *kmalloc(size_t size)
{
	if (unlikely(size == 0)) {
		return NULL;
	}
	if (!kalloc_inited) {
		return buddy_alloc(ALIGN_UP(size, PAGE_SIZE));
	}
	if (size <= KALLOC_MAX_MEM_OBJ_SIZE) {
		return kmem_cache_alloc(
		    &kalloc_mem_pool[size2index(size)][r_tp()]);
	} else if (size <= (PAGE_SIZE << BUDDY_MAX_ORDER)) {
		return buddy_alloc(size);
	}
	return NULL;
}

void *kzalloc(size_t size)
{
	void *ptr = kmalloc(size);
	if (ptr) {
		memset(ptr, 0, size); // 清零分配的内存
	}
	return ptr;
}

void *kcalloc(size_t nitems, size_t size)
{
	if (nitems && size > SIZE_MAX / nitems) {
		warnf("kcalloc overflow");
		return NULL; // overflow!
	}
	return kzalloc(nitems * size);
}

void *krealloc(void *ptr, size_t size)
{
	if (!ptr)
		return kmalloc(size);
	if (size == 0) {
		kfree(ptr);
		return NULL;
	}

	struct page *page =
	    addr2page((void *)PAGE_ALIGN_DOWN((uintptr_t)ptr));
	size_t old_size;
	if (page->flags & PM_SLAB)
		old_size = kmem_ptr_size(ptr);
	else
		old_size = 1UL << (page->order + PAGE_SHIFT);

	void *new_ptr = kmalloc(size);
	if (!new_ptr)
		return NULL;

	size_t copy = old_size < size ? old_size : size;
	memcpy(new_ptr, ptr, copy);
	kfree(ptr);
	return new_ptr;
}

void kfree(void *addr)
{
	struct page *page = addr2page((void *)PAGE_ALIGN_DOWN((uintptr_t)addr));
	if (page == NULL) {
		warnf("trying free an invalid ptr: %p", addr);
		return;
	}

	/* Debug: catch pages with both flags (double-allocation) */
	if ((page->flags & (PM_SLAB | PM_BUDDY)) == (PM_SLAB | PM_BUDDY))
		panic("kfree: page %p has both PM_SLAB and PM_BUDDY!", addr);

	if (page->flags & PM_SLAB)
		kmem_cache_free(addr);
	else if (page->flags & PM_BUDDY)
		buddy_free(addr);
	else
		warnf("trying free an invalid ptr: %p", addr);
}

/* page allocator: bypass slab, use buddy directly (Linux 5.1 style) */
void *kzalloc_page(void)
{
	void *addr = buddy_alloc_page();
	if (addr)
		memset(addr, 0, PAGE_SIZE);
	return addr;
}

void kfree_page(void *addr)
{
	buddy_free_page(addr);
}