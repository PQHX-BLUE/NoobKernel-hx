#include <misc/log.h>
#include <mm/pagetable.h>
#include <mm/vm.h>
#include <mm/kalloc.h>
#include <mm/pm.h>
#include <task/proc.h>
#include <mm/vma.h>
#include <ipc/signal.h>
#include <trap/trap.h>
#include <misc/align.h>
#include <misc/string.h>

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

/*
 * do_page_fault — handle user-space page faults.
 *
 * cause: LoadPageFault (13), StorePageFault (15), or InstructionPageFault (12)
 *
 * Logic:
 *  1. Look up VMA covering faddr — if none, check stack growth; else SIGSEGV
 *  2. Check VMA permissions against access type: Store->!W=SIGSEGV, Exec->!X=SIGILL
 *  3. COW: if PTE exists with M flag but no W, and VMA is writable
 *     (refs=1 -> re-enable W; refs>1 -> copy page, remap RW)
 *  4. Demand paging: if no PTE or no M flag, allocate zero page, map RW
 */
int do_page_fault(struct proc *p, uintptr_t faddr, int cause)
{
	uintptr_t va = PAGE_ALIGN_DOWN(faddr);
	pte_t *pte;
	struct vma *vma;

	if (!p || !p->pagetable)
		return -1;

	/* ── 1. Find the VMA covering this address ── */
	vma = vma_lookup(p, va);

	/* ── 2. Check permissions ── */
	if (!vma) {
		/* No VMA: check if it's a stack growth page */
		uintptr_t sp = p->tf ? p->tf->sp : USER_TOP;
		if (va >= PAGE_ALIGN_DOWN(sp - PAGE_SIZE) && va < USER_TOP) {
			/* auto-grow stack */
			goto alloc_page;
		}
		p->sig_pending |= (1ULL << SIGSEGV);
		errorf("do_page_fault: no VMA for va=%p pid=%d", va, p->pid);
		return -1;
	}

	if (cause == StorePageFault && !(vma->perm & PTE_W)) {
		p->sig_pending |= (1ULL << SIGSEGV);
		errorf("do_page_fault: write to non-writable VMA va=%p", va);
		return -1;
	}

	if (cause == InstructionPageFault && !(vma->perm & PTE_X)) {
		p->sig_pending |= (1ULL << SIGILL);
		errorf("do_page_fault: exec on non-executable VMA va=%p", va);
		return -1;
	}

	/* ── 3. Look up the existing PTE ── */
	pte = va2pte(p->pagetable, va, false);

	if (pte && (*pte & PTE_M)) {
		/*
		 * PTE exists with M flag.
		 * StorePageFault on a mapped page with !W: COW candidate.
		 */
		if (cause == StorePageFault && !(*pte & PTE_W)) {
			uintptr_t old_pa = PTE2PA(*pte);
			struct page *pg = addr2page((void *)old_pa);

			/* Fast path: only owner, just re-enable W */
			if (pg->refs == 1) {
				*pte |= PTE_W;
				sfence_vma();
				return 0;
			}

			/* Slow path: allocate new page, copy, decrement old refs */
			void *new_page = kzalloc_page();
			if (!new_page) {
				p->sig_pending |= (1ULL << SIGSEGV);
				return -1;
			}
			memcpy(new_page, (void *)old_pa, PAGE_SIZE);
			pg->refs--;
			*pte = PA2PTE((uintptr_t)new_page)
			      | (PTE_FLAGS(*pte) | PTE_W | PTE_M);
			sfence_vma();
			return 0;
		}
		/* LoadPageFault on present PTE: shouldn't happen, but tolerate */
		return 0;
	}

alloc_page:
	/* ── 4. Demand-paging: allocate and map a zero page ── */
	{
		void *page = kzalloc_page();
		if (!page) {
			p->sig_pending |= (1ULL << SIGSEGV);
			return -1;
		}
		int perm = PTE_R | PTE_U | PTE_V | PTE_M;
		if (!vma || (vma->perm & PTE_W))
			perm |= PTE_W;
		if (vma && (vma->perm & PTE_X))
			perm |= PTE_X;
		if (mappages(p->pagetable, va, (uintptr_t)page, 1, perm)) {
			kfree_page(page);
			p->sig_pending |= (1ULL << SIGSEGV);
			return -1;
		}
		return 0;
	}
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
