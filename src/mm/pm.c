#include <mm/pm.h>
#include <mm/layout.h>
#include <misc/stdint.h>
#include <misc/list.h>
#include <mm/early.h>
#include <mm/kalloc.h>
#include <mm/buddy.h>
#include <misc/log.h>
#include <misc/errno.h>

struct page pages[PAGE_NUM];

extern size_t buddy_free_pages;

static inline int addr2index(uintptr_t addr)
{
	return (addr >= PM_START && addr < PM_END) ?
		       (addr - PM_START) / PAGE_SIZE :
		       -1;
}

static inline uintptr_t index2addr(int index)
{
	return (index >= 0 && index < PAGE_NUM) ? PM_START + index * PAGE_SIZE :
						  (uintptr_t)NULL;
}

static int pm_pages_init()
{
	// 初始时所有页均为空闲
	for (int i = 0; i < PAGE_NUM; i++) {
		pages[i].refs = 0;
		pages[i].flags = 0;
	}

	// 设置SBI代码页面属性
	for (uintptr_t addr = SBI_BASE; addr < KERNEL_BASE; addr += PAGE_SIZE) {
		int index = addr2index(addr);
		if (index != -1) {
			pages[index].flags = PM_STATIC;
		} else {
			return -EINVAL;
		}
	}

	// 设置内核代码页面属性
	for (uintptr_t addr = KERNEL_BASE; addr < KERNEL_END;
	     addr += PAGE_SIZE) {
		int index = addr2index(addr);
		if (index != -1) {
			pages[index].flags = PM_STATIC;
		} else {
			return -EINVAL;
		}
	}

	// 设置early heap页面属性
	for (uintptr_t addr = EARLY_HEAP_BASE; addr < EARLY_HEAP_END;
	     addr += PAGE_SIZE) {
		int index = addr2index(addr);
		if (index != -1) {
			pages[index].flags = PM_STATIC;
		} else {
			return -EINVAL;
		}
	}

	// 设置buddy系统页面属性
	for (uintptr_t addr = BUDDY_SYSTEM_BASE; addr < BUDDY_SYSTEM_END;
	     addr += PAGE_SIZE) {
		int index = addr2index(addr);
		if (index != -1) {
			pages[index].flags = PM_STATIC | PM_BUDDY;
			pages[index].order =
				BUDDY_MAX_ORDER + 1; //表示这个页属于某个大块
			pages[index].private = NULL;
		} else {
			return -EINVAL;
		}
	}

	return 0;
}

void print_pm_layout()
{
	printf("\x1b[92mphysical memory layout:\n");
	printf("  SBI        [%p - %p]\n", SBI_BASE, KERNEL_BASE);
	printf("  KERNEL     [%p - %p]\n", KERNEL_BASE, KERNEL_END);
	printf("  EARLY HEAP [%p - %p]\n", EARLY_HEAP_BASE, EARLY_HEAP_END);
	printf("  BUDDY      [%p - %p]\n", BUDDY_SYSTEM_BASE, BUDDY_SYSTEM_END);
	printf("\x1b[0m");
}

int pm_init()
{
	int ret = pm_pages_init();
	if (ret)
		return ret;

	early_init();

	ret = buddy_init();
	if (ret)
		return ret;

	kalloc_init();

	infof("Free Pages: %zu, Usage: %u%%", get_free_pages_num(),
	      100 - get_free_pages_num() * 100ULL / PAGE_NUM);

	return 0;
}

struct page *addr2page(void *addr)
{
	int index = addr2index((uintptr_t)addr);
	if (index == -1) {
		return NULL;
	}
	return &pages[index];
}

void *page2addr(struct page *page)
{
	if (page == NULL || page < &pages[0] || page > &pages[PAGE_NUM - 1] ||
	    !ALIGNED(page, sizeof(struct page))) {
		return NULL;
	}
	int index =
		((uintptr_t)page - (uintptr_t)&pages[0]) / sizeof(struct page);
	return (void *)index2addr(index);
}

size_t get_free_pages_num()
{
	return buddy_free_pages;
}