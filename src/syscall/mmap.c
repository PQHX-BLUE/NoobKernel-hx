#include <syscall/syscall.h>
#include <task/proc.h>
#include <task/sched.h>
#include <mm/kalloc.h>
#include <mm/pagetable.h>
#include <mm/pm.h>
#include <mm/vm.h>
#include <mm/vma.h>
#include <misc/string.h>
#include <misc/errno.h>
#include <misc/align.h>
#include <misc/log.h>
#include <hal/riscv.h>
#include <fs/file.h>
#include <fs/vfs.h>
#include <fs/fd_table.h>

#define MAP_SHARED       0x01
#define MAP_PRIVATE      0x02
#define MAP_FIXED        0x10
#define MAP_ANONYMOUS    0x20

#define PROT_READ        0x1
#define PROT_WRITE       0x2
#define PROT_EXEC        0x4

#define MADV_NORMAL      0
#define MADV_DONTNEED    4

static int prot_to_pte(int prot)
{
	int pte = PTE_V | PTE_U;
	if (prot & 0x1) pte |= PTE_R;
	if (prot & 0x2) pte |= PTE_W;
	if (prot & 0x4) pte |= PTE_X;
	return pte;
}

static uintptr_t mmap_base = 0;

static uintptr_t __attribute__((noinline))
find_free_addr(struct proc *p, size_t size)
{
	/* Simple ASLR: randomize mmap base once using timer entropy. */
	if (mmap_base == 0) {
		uint64_t rand = r_time() & 0xFFFFF; /* ~1 MB range */
		rand = ALIGN_DOWN(rand, PAGE_SIZE);
		mmap_base = 0x10000000 + rand;
	}

	uintptr_t va = mmap_base;
	mmap_base += PAGE_ALIGN_UP(size);
	if (mmap_base > USER_TOP)
		mmap_base = 0x10000000;
	return va;
}

int64_t sys_mmap(void)
{
	struct proc *p = thiscpu()->proc;
	uintptr_t addr = arg_ptr(0);
	size_t length = arg_size(1);
	int prot = arg_int(2);
	int flags = arg_int(3);
	int fd_val = arg_int(4);
	off_t offset = (off_t)arg_raw(5);

	if (length == 0) {
		return -EINVAL;
	}

	size_t npages = (length + PAGE_SIZE - 1) / PAGE_SIZE;
	int pte_perm = prot_to_pte(prot);
	uintptr_t va;
	struct file *file = NULL;

	if (!(flags & MAP_ANONYMOUS)) {
		if (fdnum(4, &fd_val) < 0)
			return -EBADF;
		file = fd_get(p->fd_table, fd_val);
		if (!file)
			return -EBADF;
	}

	if (addr)
		va = PAGE_ALIGN_DOWN(addr);
	else
		va = find_free_addr(p, npages * PAGE_SIZE);

	if (!va || va + npages * PAGE_SIZE > USER_TOP) {
		if (file) fdput(file);
		return -ENOMEM;
	}

	if (flags & MAP_FIXED) {
		unmappages(p->pagetable, va, npages);
		vma_remove(p, va, npages * PAGE_SIZE);
	} else {
		pte_t *pte = va2pte(p->pagetable, va, false);
		if (pte && (*pte & PTE_M)) {
			if (file) fdput(file);
			return -EADDRINUSE;
		}
	}

	struct vma *vma = vma_create(va, npages * PAGE_SIZE, pte_perm,
				     (flags & MAP_ANONYMOUS) ? VMA_ANON
							       : VMA_FILE);
	if (!vma) {
		if (file)
			fdput(file);
		return -ENOMEM;
	}

	if (file) {
		vma->file = file;
		vma->offset = offset;
	}

	if (vma_insert(p, vma) < 0) {
		if (file)
			fdput(file);
		kfree(vma);
		return -ENOMEM;
	}

	return va;
}

int64_t sys_munmap(void)
{
	struct proc *p = thiscpu()->proc;
	uintptr_t start = arg_ptr(0);
	size_t length = arg_size(1);

	if (!PAGE_ALIGNED(start) || length == 0)
		return -EINVAL;

	size_t npages = (length + PAGE_SIZE - 1) / PAGE_SIZE;
	unmappages(p->pagetable, start, npages);
	vma_remove(p, start, npages * PAGE_SIZE);
	return 0;
}

int64_t sys_mprotect(void)
{
	struct proc *p = thiscpu()->proc;
	uintptr_t start = arg_ptr(0);
	size_t len = arg_size(1);
	int prot = arg_int(2);

	if (!PAGE_ALIGNED(start))
		return -EINVAL;
	if (len == 0)
		return 0;

	uintptr_t end;
	if (__builtin_add_overflow(start, len, &end))
		return -ENOMEM;

	start = PAGE_ALIGN_DOWN(start);
	end = PAGE_ALIGN_UP(end);

	if (end > USER_TOP)
		return -ENOMEM;

	int flags = PTE_U | PTE_V;
	if (prot & PROT_READ)  flags |= PTE_R;
	if (prot & PROT_WRITE) flags |= PTE_W;
	if (prot & PROT_EXEC)  flags |= PTE_X;

	bool found = false;
	struct list_head *pos;
	list_for_each(pos, &p->vma) {
		struct vma *v = list_entry(pos, struct vma, list);
		uintptr_t vstart = v->start;
		uintptr_t vend = v->start + v->length;

		if (vstart >= end || vend <= start)
			continue;

		found = true;

		uintptr_t va_start = (vstart > start) ? vstart : start;
		uintptr_t va_end = (vend < end) ? vend : end;

		for (uintptr_t va = va_start; va < va_end; va += PAGE_SIZE) {
			pte_t *pte = va2pte(p->pagetable, va, false);
			if (pte && (*pte & PTE_V)) {
				*pte = (*pte & ~(PTE_R | PTE_W | PTE_X)) |
				       (flags & (PTE_R | PTE_W | PTE_X));
			}
		}

		if (vstart >= start && vend <= end)
			v->perm = flags;
	}

	if (!found)
		return -ENOMEM;

	sfence_vma();
	return 0;
}

int64_t sys_madvise(void)
{
	struct proc *p = thiscpu()->proc;
	uintptr_t start = arg_ptr(0);
	size_t len = arg_size(1);
	int advice = arg_int(2);

	start = ALIGN_DOWN(start, PAGE_SIZE);
	len = ALIGN_UP(len, PAGE_SIZE);

	switch (advice) {
	case MADV_NORMAL:
		return 0;
	case MADV_DONTNEED:
		/* Free physical pages, clear PTEs, keep VMA */
		for (uintptr_t va = start; va < start + len; va += PAGE_SIZE) {
			pte_t *pte = va2pte(p->pagetable, va, false);
			if (pte && (*pte & PTE_V)) {
				uintptr_t pa = PTE2PA(*pte);
				struct page *pg = addr2page((void *)pa);
				int refs = pg ? page_ref_dec(pg) : 0;
				if (refs == 0)
					kfree_page((void *)pa);
				*pte = 0;
			}
		}
		sfence_vma();
		return 0;
	default:
		return -EINVAL;
	}
}
