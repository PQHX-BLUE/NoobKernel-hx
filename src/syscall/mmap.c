#include <syscall/syscall.h>
#include <task/proc.h>
#include <task/sched.h>
#include <mm/kalloc.h>
#include <mm/pagetable.h>
#include <mm/vm.h>
#include <mm/vma.h>
#include <misc/string.h>
#include <misc/errno.h>
#include <misc/align.h>
#include <misc/log.h>
#include <fs/file.h>
#include <fs/vfs.h>
#include <fs/fd_table.h>

#define MAP_SHARED       0x01
#define MAP_PRIVATE      0x02
#define MAP_FIXED        0x10
#define MAP_ANONYMOUS    0x20

static int prot_to_pte(int prot)
{
	int pte = PTE_V | PTE_U;
	if (prot & 0x1) pte |= PTE_R;
	if (prot & 0x2) pte |= PTE_W;
	if (prot & 0x4) pte |= PTE_X;
	return pte;
}

static uintptr_t mmap_next = 0x10000000;

static uintptr_t __attribute__((noinline))
find_free_addr(struct proc *p, size_t size)
{
	uintptr_t va = mmap_next;
	mmap_next += PAGE_ALIGN_UP(size);
	if (mmap_next > USER_TOP)
		mmap_next = 0x10000000;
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

	loff_t saved_off = file ? file->f_pos : 0;

	for (size_t i = 0; i < npages; i++) {
		void *page = kzalloc_page();
		if (!page) {
			if (file) { file->f_pos = saved_off; fdput(file); }
			return -ENOMEM;
		}
		uintptr_t page_va = va + i * PAGE_SIZE;

		if (file) {
			loff_t read_off = offset + (loff_t)i * PAGE_SIZE;
			vfs_lseek(file, read_off, SEEK_SET);
			ssize_t nr = vfs_read(file, page, PAGE_SIZE);
			if (nr < 0)
				memset(page, 0, PAGE_SIZE);
		}

		if (mappages(p->pagetable, page_va, (uintptr_t)page, 1,
			     pte_perm | PTE_M)) {
			kfree_page(page);
			if (file) { file->f_pos = saved_off; fdput(file); }
			return -ENOMEM;
		}
	}

	if (file)
		file->f_pos = saved_off;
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
