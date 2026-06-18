#include <misc/errno.h>
#include <misc/log.h>
#include <misc/string.h>
#include <hal/riscv.h>
#include <mm/kalloc.h>
#include <mm/pagetable.h>
#include <mm/pm.h>
#include <mm/vm.h>
#include <misc/align.h>

pte_t *va2pte(pagetable_t pagetable, uintptr_t va, bool alloc)
{
	for (int level = 2; level > 0; level--) {
		pte_t *pte = &pagetable[PX(level, va)];
		if (*pte & PTE_V) {
			// 如果已有下一级页表，则进入下一级寻找
			pagetable = (pagetable_t)PTE2PA(*pte);
		} else {
			// 如果下一级页表没创建且：
			//    需要创建：分配一页内存存放下一级页表
			//    无需创建：直接返回NULL表示未找到
			if (!alloc || (pagetable = kzalloc_page()) == NULL)
				return NULL;
			*pte = PA2PTE(pagetable) | PTE_V;
		}
	}
	return &pagetable[PX(0, va)];
}

uintptr_t walkaddr(pagetable_t pagetable, uintptr_t va)
{
	pte_t *pte;
	uintptr_t pa;

	if (va >= VM_END)
		return 0;

	pte = va2pte(pagetable, va, false);
	if (pte == 0)
		return 0;
	if ((*pte & PTE_M) == 0)
		return 0;
	pa = PTE2PA(*pte);
	return pa;
}

pagetable_t pagetable_create() { return kzalloc_page(); }

static void pagetable_destroy_level(pagetable_t pagetable, int level)
{
	if (pagetable == NULL)
		return;

	if (level > 0) {
		for (int i = 0; i < PTES_PER_PAGE; i++) {
			pte_t pte = pagetable[i];
			if (pte & PTE_V) {
				pagetable_t child =
				    (pagetable_t)PTE2PA(pte);
				pagetable_destroy_level(child, level - 1);
			}
		}
	} else {
		/* level == 0: free leaf physical pages owned by the buddy allocator */
		for (int i = 0; i < PTES_PER_PAGE; i++) {
			pte_t pte = pagetable[i];
			if (pte & PTE_M) {
				void *leaf = (void *)PTE2PA(pte);
				struct page *pg = addr2page(leaf);
				if (pg && (pg->flags & PM_BUDDY))
					kfree_page(leaf);
			}
		}
	}

	kfree_page(pagetable);
}

void pagetable_destroy(pagetable_t pagetable)
{
	if (pagetable == NULL)
		return;
	pagetable_destroy_level(pagetable, 2); // Sv39 根页表是 level 2
}

int mappages(pagetable_t pagetable, uintptr_t va, uintptr_t pa, size_t npages,
	     int perm)
{
	if (pagetable == NULL)
		return -EINVAL;
	if (!PAGE_ALIGNED(va) || !PAGE_ALIGNED(pa))
		return -EINVAL;
	if (npages == 0)
		return 0;
	if (va + npages * PAGE_SIZE > VM_END)
		return -ERANGE;
	if (pa + npages * PAGE_SIZE > PM_END)
		return -ERANGE;
	pte_t *pte;
	perm &= 0x3f;
	for (size_t i = 0; i < npages; i++) {
		pte = va2pte(pagetable, va + i * PAGE_SIZE, true);
		if (!pte)
			return -ENOMEM;
		if (*pte & PTE_M) {
			return -EADDRINUSE;
		}
		*pte = PA2PTE(pa + i * PAGE_SIZE) | perm | PTE_M;
	}
	return 0;
}

/* After clearing a PTE at `va`, check if the containing page table
 * at `level` is now empty. If so, free it and clear the parent PTE. */
static void try_free_pte_level(pagetable_t pagetable, uintptr_t va, int level)
{
	if (level <= 0 || level > 2)
		return;

	pagetable_t ptbl = pagetable;
	/* Walk down to the parent page table that contains the PTE at `level`. */
	for (int l = 2; l > level; l--) {
		pte_t *pte = &ptbl[PX(l, va)];
		if (!(*pte & PTE_V))
			return;
		ptbl = (pagetable_t)PTE2PA(*pte);
	}

	pte_t *parent_pte = &ptbl[PX(level, va)];
	if (!(*parent_pte & PTE_V))
		return;

	pagetable_t pt = (pagetable_t)PTE2PA(*parent_pte);

	/* Check if all entries in this page table are unused. */
	for (int i = 0; i < PTES_PER_PAGE; i++) {
		if (pt[i] & (PTE_V | PTE_M))
			return;
	}

	/* All entries empty: free the page table page and clear parent PTE. */
	kfree_page(pt);
	*parent_pte = 0;

	/* Recursively check the next level up. */
	try_free_pte_level(pagetable, va, level + 1);
}

int unmappages(pagetable_t pagetable, uintptr_t vm, size_t npages)
{
	pte_t *pte;
	uintptr_t start = PAGE_ALIGN_DOWN(vm);
	uintptr_t end = start + npages * PAGE_SIZE;
	for (uintptr_t a = start; a < end; a += PAGE_SIZE) {
		if ((pte = va2pte(pagetable, a, false)) == NULL)
			continue;
		if (*pte & PTE_M) {
			void *page = (void *)PTE2PA(*pte);
			struct page *pg = addr2page(page);
			int refs = pg ? page_ref_dec(pg) : 0;
			if (refs == 0)
				kfree_page(page);
			*pte = 0;
			try_free_pte_level(pagetable, a, 1);
		} else {
			debugf("trying unmap not mapped page");
		}
	}
	sfence_vma();
	return 0;
}
