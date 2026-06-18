#include <misc/log.h>
#include <misc/string.h>
#include <mm/pagetable.h>
#include <mm/vm.h>
#include <mm/kalloc.h>
#include <mm/pm.h>
#include <mm/vma.h>
#include <trap/trap.h>
#include <ipc/signal.h>
#include <fs/file.h>
#include <fs/vfs.h>

extern char s_text[];
extern char e_text[];
extern char s_rodata[];
extern char e_rodata[];
extern char s_data[];
extern char e_data[];
extern char s_bss[];
extern char e_bss[];
extern char ekernel[];
extern char trampoline[];

pagetable_t kpagetable;

uintptr_t va2pa(pagetable_t pagetable, uintptr_t va)
{
	uintptr_t page = walkaddr(pagetable, va);
	if (page == 0)
		return 0;
	return page | (va & 0xFFFULL);
}

static inline int kmappages(pagetable_t pagetable, uintptr_t va, uintptr_t pa,
			    size_t npages, int perm)
{
	return mappages(pagetable, va, pa, npages, (perm & ~PTE_U) | PTE_V);
}

static inline void devminit()
{
	if (kmappages(kpagetable, 0, 0, PM_START / PAGE_SIZE, PTE_R | PTE_W)) {
		panic("mapping device memory");
	}
}

void kvminit()
{
	kpagetable = pagetable_create();

	// 设备地址空间
	devminit();
	
	// 内核text段
	if (kmappages(kpagetable, KVM(s_text), (uintptr_t)s_text,
		      ((uintptr_t)e_text - (uintptr_t)s_text) / PAGE_SIZE,
		      PTE_R | PTE_X)) {
		panic("mapping kernel text seg");
	}

	// 内核rodata段
	if (kmappages(kpagetable, KVM(s_rodata), (uintptr_t)s_rodata,
		      ((uintptr_t)e_rodata - (uintptr_t)s_rodata) / PAGE_SIZE,
		      PTE_R)) {
		panic("mapping kernel rodata seg");
	}

	// 内核data&bss段
	if (kmappages(kpagetable, KVM(s_data), (uintptr_t)s_data,
		      ((uintptr_t)e_bss - (uintptr_t)s_data) / PAGE_SIZE,
		      PTE_R | PTE_W)) {
		panic("mapping kernel data&bss seg");
	}

	// 跳板页
	if (kmappages(kpagetable, TRAMPOLINE, (uintptr_t)trampoline, 1,
		      PTE_R | PTE_X | PTE_G)) {
		panic("mapping kernel trampoline");
	}

	// 信号返回跳板页
	void *sigpage = kzalloc_page();
	if (!sigpage)
		panic("kvminit: no mem for signal trampoline");
	*(u32 *)sigpage = 0x00000073;
	if (kmappages(kpagetable, SIGNAL_TRAMPOLINE, (uintptr_t)sigpage, 1,
		      PTE_R | PTE_X | PTE_G)) {
		panic("mapping signal trampoline");
	}

	// 剩余内存
	if (kmappages(kpagetable, KVM(ekernel), (uintptr_t)ekernel,
		      (PM_END - (uintptr_t)ekernel) / PAGE_SIZE, PTE_R | PTE_W)) {
		panic("mapping remaining memory");
	}

	w_satp(MAKE_SATP(kpagetable));
	sfence_vma();
	infof("enable pageing at %p", r_satp());
}

int do_page_fault(struct proc *p, uintptr_t faddr, int cause)
{
	if (!p || faddr >= USER_TOP)
		return -1;

	/* find the VMA covering this address */
	struct vma *v = vma_find(p, faddr);

	/* Stack auto-growth: fault is in the guard page (one page
	 * immediately below the stack VMA).  Expand the VMA downward
	 * so the demand-zero path below can map the new page.
	 * Conditions:
	 *  - user trapframe exists
	 *  - fault is below current sp
	 *  - fault is above the stack_limit floor (8 MB)
	 *  - fault is exactly in the page adjacent to the stack VMA
	 */
	if (!v && p->tf && faddr >= p->stack_limit && faddr < p->tf->sp) {
		struct vma *stack_vma = NULL;
		struct list_head *pos;
		list_for_each(pos, &p->vma) {
			struct vma *vm = list_entry(pos, struct vma, list);
			if (vm->type == VMA_STACK) {
				stack_vma = vm;
				break;
			}
		}
		if (stack_vma) {
			uintptr_t fpage = ALIGN_DOWN(faddr, PAGE_SIZE);
			/* only expand into the page immediately below the
			 * current stack bottom (the guard page); jumping
			 * further means a real SIGSEGV */
			if (fpage >= stack_vma->start - PAGE_SIZE &&
			    fpage < stack_vma->start &&
			    fpage >= p->stack_limit) {
				stack_vma->start = fpage;
				stack_vma->length += PAGE_SIZE;
				v = stack_vma;
			}
		}
	}

	if (!v)
		return -1;

	/* check permissions */
	int need_perm;
	if (cause == LoadPageFault || cause == InstructionPageFault)
		need_perm = PTE_R;
	else if (cause == StorePageFault)
		need_perm = PTE_W;
	else
		return -1;

	if (!(v->perm & need_perm))
		return -1;

	uintptr_t va = ALIGN_DOWN(faddr, PAGE_SIZE);

	/* COW handling: read-only page in a writable VMA */
	if (cause == StorePageFault && (v->perm & PTE_W)) {
		pte_t *pte = va2pte(p->pagetable, va, false);
		if (pte && (*pte & PTE_V) && !(*pte & PTE_W)) {
			uintptr_t pa = PTE2PA(*pte);
			struct page *pg = addr2page((void *)pa);
			if (pg && page_ref_count(pg) > 1) {
				/* True COW: allocate new page and copy */
				void *new_page = kzalloc_page();
				if (!new_page)
					return -1;
				memcpy(new_page, (void *)pa, PAGE_SIZE);
				uint64_t flags = PTE_FLAGS(*pte) | PTE_W;
				*pte = PA2PTE((uintptr_t)new_page) | flags;
				page_ref_dec(pg);
				sfence_vma();
				return 0;
			} else if (pg && page_ref_count(pg) == 1) {
				/* Last reference: just grant write */
				*pte |= PTE_W;
				sfence_vma();
				return 0;
			}
		}
	}

	/* File-backed mapping: fault in the page from the backing file. */
	if (v->type == VMA_FILE) {
		void *page = kzalloc_page();
		if (!page)
			return -1;

		struct file *fp = v->file;
		if (!fp) {
			kfree_page(page);
			return -1;
		}

		size_t pgoff = (va - v->start) / PAGE_SIZE;
		loff_t read_off = v->offset + (loff_t)pgoff * PAGE_SIZE;

		loff_t saved_off = fp->f_pos;
		vfs_lseek(fp, read_off, SEEK_SET);
		ssize_t nr = vfs_read(fp, page, PAGE_SIZE);
		if (nr < 0)
			nr = 0;
		if ((size_t)nr < PAGE_SIZE)
			memset((char *)page + nr, 0, PAGE_SIZE - nr);
		fp->f_pos = saved_off;

		int pte_flags = (v->perm & (PTE_R | PTE_W | PTE_X | PTE_U)) |
				PTE_V | PTE_M;
		if (mappages(p->pagetable, va, (uintptr_t)page, 1, pte_flags) < 0) {
			kfree_page(page);
			return -1;
		}
		return 0;
	}

	/* allocate a zero-filled page and map it */
	void *page = kzalloc_page();
	if (!page)
		return -1;

	int pte_flags = PTE_R | PTE_U | PTE_V | PTE_M;
	if (v->perm & PTE_W)
		pte_flags |= PTE_W;
	if (v->perm & PTE_X)
		pte_flags |= PTE_X;

	if (mappages(p->pagetable, va, (uintptr_t)page, 1, pte_flags) < 0) {
		kfree_page(page);
		return -1;
	}

	memset(page, 0, PAGE_SIZE);
	return 0;
}
