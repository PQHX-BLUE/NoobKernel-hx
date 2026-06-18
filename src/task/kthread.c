// kthread.c
#include <task/proc.h>
#include <task/sched.h>
#include <task/kthread.h>
#include <trap/trap.h>
#include <mm/kalloc.h>
#include <mm/pagetable.h>
#include <mm/buddy.h>
#include <mm/vm.h>
#include <mm/vma.h>
#include <misc/string.h>
#include <misc/log.h>
#include <misc/elf.h>
#include <misc/align.h>
#include <fs/file.h>
#include <fs/fd_table.h>
#include <syscall/syscall.h>
#include <hal/riscv.h>
#include <hal/uart.h>
#include <fs/uartdev.h>

extern void kthread_start(void);

struct proc *kthread_create(int (*fn)(void *), void *arg, const char *name)
{
	struct proc *p = alloc_proc();
	if (!p)
		return NULL;

	// 1. 设置基本信息
	if (name)
		strncpy(p->comm, name, sizeof(p->comm));
	p->pid = alloc_pid();
	p->tgid = p->pid;
	p->pagetable = kpagetable; // 共享内核页表
	p->lock = SPINLOCK_INITIALIZER(name);
	// 2. 分配内核栈（1 页足够）
	p->kstack = buddy_alloc(PAGE_SIZE * 5); /* 4 stack + 1 guard */
	if (!p->kstack) {
		free_proc(p);
		return NULL;
	}
	/* Guard page at bottom; real stack starts at offset PAGE_SIZE. */
	*(u32 *)((u8 *)p->kstack + PAGE_SIZE) = 0xDEADBEEF;
	*(u32 *)((u8 *)p->kstack + PAGE_SIZE + 4) = 0xDEADBEEF;

	// 3. 初始化上下文
	// 栈顶对齐（RISC-V ABI 要求 16 字节对齐）
	u64 stack_top = (u64)p->kstack + PAGE_SIZE + KSTACK_SIZE;
	stack_top &= ~0xF; // 16-byte align

	// 设置初始 context
	p->ctx.ra = (u64)kthread_start; // 返回地址 = kthread_start
	p->ctx.sp = stack_top;

	// 将 fn 和 arg 压入栈中，供 kthread_start 使用
	u64 *args = (u64 *)(stack_top - 16);
	args[0] = (u64)fn;
	args[1] = (u64)arg;

	// 调整 sp，为参数留出空间（kthread_start 会读取）
	p->ctx.sp = stack_top - 16;

	// 4. 设置状态为 RUNNABLE
	p->state = PROC_RUNNABLE;

	// 5. 加入调度队列（当前 CPU）
	enqueue_proc(r_tp(), p);

	return p;
}

void kthread_exit(int ret_code)
{
	struct proc *p = thiscpu()->proc;
	if (!p)
		panic("kthread_exit: no current proc");

	if (p->pid == 2) {
		infof("init process exited, shutting down");
		arch_shutdown();
	}

	// infof("kthread %s exited with code %d", p->comm, ret_code);

	p->exit_code = ret_code;
	if (p->child_tidp) {
		u64 zero = 0;
		copyout(p->pagetable, p->child_tidp, &zero, sizeof(zero));
	}

	/*
	 * Free user page table and all mapped physical pages.
	 * Safe to do here: the page table is not used for
	 * kernel stack operations.
	 */
	if (0) {
		pagetable_destroy(p->pagetable);
		p->pagetable = NULL;
	}

	/*
	 * kstack and tf are freed by the parent in wait4,
	 * because we are still running on this kstack.
	 */

	reparent_to_init(p);
	p->state = PROC_ZOMBIE;

	// errorf("kthread_exit: pid=%d parent=%p parent_state=%d",
	//        p->pid, p->parent,
	//        p->parent ? p->parent->state : -1);

	if (p->parent)
		wakeup(p->parent);

	// errorf("kthread_exit: after wakeup parent_state=%d",
	//        p->parent ? p->parent->state : -1);

	sched_yield();
	panic("kthread_exit returned");
}

extern char _binary_shell_bin_start[];
extern char _binary_shell_bin_end[];

struct elf_info {
	uintptr_t entry;
	uintptr_t min_va;
	uintptr_t max_va;
};

static int load_elf_mem(pagetable_t pagetable, const void *elf, size_t size,
			struct elf_info *info)
{
	const struct elf64_ehdr *ehdr = (const struct elf64_ehdr *)elf;

	if (size < sizeof(struct elf64_ehdr))
		return -1;
	if (ehdr->e_ident[0] != ELFMAG0 || ehdr->e_ident[1] != ELFMAG1 ||
	    ehdr->e_ident[2] != ELFMAG2 || ehdr->e_ident[3] != ELFMAG3)
		return -1;
	if (ehdr->e_ident[EI_CLASS] != ELFCLASS64)
		return -1;
	if (ehdr->e_ident[EI_DATA] != ELFDATA2LSB)
		return -1;
	if (ehdr->e_type != ET_EXEC && ehdr->e_type != ET_DYN)
		return -1;
	if (ehdr->e_machine != EM_RISCV)
		return -1;

	info->entry = ehdr->e_entry;
	info->min_va = VM_END;
	info->max_va = 0;

	const struct elf64_phdr *phdrs =
	    (const struct elf64_phdr *)((const char *)elf + ehdr->e_phoff);

	for (int i = 0; i < ehdr->e_phnum; i++) {
		const struct elf64_phdr *phdr = &phdrs[i];

		if (phdr->p_type != PT_LOAD)
			continue;

		uintptr_t va_start = PAGE_ALIGN_DOWN(phdr->p_vaddr);
		uintptr_t va_end = PAGE_ALIGN_UP(phdr->p_vaddr + phdr->p_memsz);

		if (va_start < info->min_va)
			info->min_va = va_start;
		if (va_end > info->max_va)
			info->max_va = va_end;

		int perm = PTE_V | PTE_U;
		if (phdr->p_flags & PF_R)
			perm |= PTE_R;
		if (phdr->p_flags & PF_W)
			perm |= PTE_W;
		if (phdr->p_flags & PF_X)
			perm |= PTE_X;

		size_t npages = (va_end - va_start) / PAGE_SIZE;
		for (size_t j = 0; j < npages; j++) {
			uintptr_t va = va_start + j * PAGE_SIZE;
			void *page = kzalloc_page();
			if (!page)
				return -1;

			const char *src = (const char *)elf + phdr->p_offset;
			uintptr_t data_start = (va > phdr->p_vaddr)
			    ? va
			    : phdr->p_vaddr;
			uintptr_t data_end =
			    (va + PAGE_SIZE <
			     phdr->p_vaddr + phdr->p_filesz)
			    ? (va + PAGE_SIZE)
			    : (phdr->p_vaddr + phdr->p_filesz);
			if (data_end > data_start) {
				size_t copy_len = data_end - data_start;
				off_t file_off =
				    data_start - phdr->p_vaddr;
				memcpy(page + (data_start - va),
				       src + file_off, copy_len);
			}

			if (mappages(pagetable, va, (uintptr_t)page, 1,
				     perm | PTE_M)) {
				kfree_page(page);
				return -1;
			}
		}
	}
	return 0;
}

struct proc *init_user_process(void)
{
	struct proc *p = alloc_proc();
	if (!p)
		return NULL;

	p->pid = alloc_pid();
	p->tgid = p->pid;
	strncpy(p->comm, "init", sizeof(p->comm));
	p->lock = SPINLOCK_INITIALIZER(p->comm);

	p->kstack = buddy_alloc(PAGE_SIZE * 5); /* 4 stack + 1 guard */
	if (!p->kstack) {
		free_proc(p);
		return NULL;
	}
	/* Guard page at bottom; real stack starts at offset PAGE_SIZE. */
	*(u32 *)((u8 *)p->kstack + PAGE_SIZE) = 0xDEADBEEF;
	*(u32 *)((u8 *)p->kstack + PAGE_SIZE + 4) = 0xDEADBEEF;

	p->pagetable = pagetable_create();
	if (!p->pagetable) {
		free_proc(p);
		return NULL;
	}

	size_t elf_size = _binary_shell_bin_end - _binary_shell_bin_start;
	struct elf_info info;
	if (load_elf_mem(p->pagetable, _binary_shell_bin_start, elf_size,
			 &info)) {
		// errorf("init_user_process: failed to load ELF");
		free_proc(p);
		return NULL;
	}
	infof("init: ELF entry=%p, va=[%p, %p)", info.entry, info.min_va,
	      info.max_va);

	/* Simple ASLR: randomize user stack top by up to 32 KB. */
	uint64_t rand_stack = (r_time() & 0x7FFF) & ~0xFULL;
	uintptr_t stack_top = USER_TOP - rand_stack;
	uintptr_t ustack_base = stack_top - USTACK_SIZE;
	int stack_perm = PTE_R | PTE_W | PTE_U | PTE_V | PTE_M;
	for (uintptr_t va = ustack_base; va < stack_top; va += PAGE_SIZE) {
		void *page = kzalloc_page();
		if (!page) {
			free_proc(p);
			return NULL;
		}
		if (mappages(p->pagetable, va, (uintptr_t)page, 1,
			     stack_perm)) {
			kfree_page(page);
			free_proc(p);
			return NULL;
		}
	}

	uintptr_t tramp_pa = walkaddr(kpagetable, TRAMPOLINE);
	if (!tramp_pa) {
		// errorf("init: TRAMPOLINE not found in kernel pagetable");
		free_proc(p);
		return NULL;
	}
	if (mappages(p->pagetable, TRAMPOLINE, tramp_pa, 1,
		     PTE_R | PTE_X | PTE_V)) {
		free_proc(p);
		return NULL;
	}

	uintptr_t sigtramp_pa = walkaddr(kpagetable, SIGNAL_TRAMPOLINE);
	if (!sigtramp_pa) {
		// errorf("init: SIGNAL_TRAMPOLINE not found in kernel pagetable");
		free_proc(p);
		return NULL;
	}
	if (mappages(p->pagetable, SIGNAL_TRAMPOLINE, sigtramp_pa, 1,
		     PTE_R | PTE_X | PTE_U | PTE_V)) {
		free_proc(p);
		return NULL;
	}

	struct trapframe *tf = kzalloc_page();
	if (!tf) {
		free_proc(p);
		return NULL;
	}
	// errorf("TRAPFRAME: pid=%d tf_pa=%p", p->pid, tf);
	extern void *watched_tf_pa;
	watched_tf_pa = tf;
	uintptr_t tf_pa = (uintptr_t)tf;
	if (mappages(p->pagetable, TRAPFRAME, tf_pa, 1,
		     PTE_R | PTE_W | PTE_V)) {
		kfree_page(tf);
		free_proc(p);
		return NULL;
	}
	p->tf = tf;

	p->tf->epc = info.entry;
	p->tf->sp = stack_top;

	u64 kstack_top = (u64)p->kstack + PAGE_SIZE + KSTACK_SIZE;
	kstack_top &= ~0xFULL;
	p->ctx.ra = (uintptr_t)usertrapret;
	p->ctx.sp = kstack_top;

	struct vma *stack_vma = vma_create(ustack_base, USTACK_SIZE,
					   PTE_R | PTE_W, VMA_STACK);
	if (stack_vma) {
		int ret = vma_insert(p, stack_vma);
		if (ret)
			vma_destroy(stack_vma);
	}

	struct vma *load_vma = vma_create(info.min_va,
					  info.max_va - info.min_va,
					  PTE_R | PTE_W | PTE_X, VMA_ANON);
	if (load_vma) {
		int ret = vma_insert(p, load_vma);
		if (ret)
			vma_destroy(load_vma);
	}

	/* install stdin/stdout/stderr backed by UART device */
	struct file *stdin_f  = uartdev_alloc_file(O_RDONLY);
	struct file *stdout_f = uartdev_alloc_file(O_WRONLY);
	struct file *stderr_f = uartdev_alloc_file(O_WRONLY);
	if (stdin_f && stdout_f && stderr_f) {
		fd_install(p->fd_table, 0, stdin_f);
		fd_install(p->fd_table, 1, stdout_f);
		fd_install(p->fd_table, 2, stderr_f);
	}

	p->state = PROC_RUNNABLE;
	enqueue_proc(r_tp(), p);

	infof("init_user_process: created pid %d", p->pid);
	uart_out_flush();
	return p;
}
