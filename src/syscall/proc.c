/* 进程控制相关系统调用：sys_fork / sys_exec / sys_wait / sys_exit / sys_getpid
 *
 * uvmcopy: 递归复制用户页表
 *   遍历父进程页表，对有 PTE_M 标记的页执行 COW 语义的深拷贝
 *   TRAMPOLINE / TRAPFRAME / SIGNAL_TRAMPOLINE 不在此复制（无 PTE_M）
 *
 * sys_fork: 创建子进程
 *   完整复制父进程的内存（uvmcopy）、trapframe、fd_table、信号状态
 *   子进程额外映射 TRAMPOLINE + SIGNAL_TRAMPOLINE
 *   关键：子进程 a0=0（fork 返回值），epc+=4（跳过父进程的 ecall）
 *   上下文 ra = usertrapret，首次调度时直接进入 usertrapret → 返回用户态
 *
 * sys_exec: 执行新程序
 *   释放旧 VMA，fetch_str 校验路径后打开 ELF 文件并加载到当前页表
 *   重新映射用户栈，创建对应 VMA 记录
 *   重置 tf->epc = ELF 入口，tf->sp = USER_TOP
 *
 * sys_wait: 等待子进程退出
 *   遍历 children 链表找 ZOMBIE 态子进程
 *   没有子进程 → -ECHILD，子进程未退出 → 睡眠等待
 *
 * sys_exit: 当前进程退出
 *   直接调用 kthread_exit 进入 ZOMBIE 状态
 *   由 wakeup(p->parent) 唤醒父进程的 sys_wait
 *
 * sys_getpid: 返回当前进程 PID
 */
#include <mm/buddy.h>
#include <syscall/syscall.h>
#include <hal/riscv.h>
#include <hal/timer.h>
#include <hal/uart.h>
#include <trap/trap.h>
#include <task/proc.h>
#include <task/sched.h>
#include <task/kthread.h>
#include <mm/kalloc.h>
#include <mm/pagetable.h>
#include <mm/vm.h>
#include <mm/vma.h>
#include <mm/pm.h>
#include <misc/string.h>
#include <misc/log.h>
#include <misc/elf.h>
#include <misc/errno.h>
#include <misc/align.h>
#include <fs/vfs.h>
#include <fs/fd_table.h>
#include <fs/file.h>
#include <sync/spinlock.h>
#include <ipc/signal.h>
#include <fs/dentry.h>
#include <fs/namei.h>

static int uvmcopy(pagetable_t old, pagetable_t new, uintptr_t start,
		   uintptr_t end)
{
	for (uintptr_t va = start; va < end; va += PAGE_SIZE) {
		pte_t *pte = va2pte(old, va, false);
		if (!pte || !(*pte & PTE_M))
			continue;

		uintptr_t pa = PTE2PA(*pte);
		struct page *pg = addr2page((void *)pa);
		if (!pg)
			return -ENOMEM;

		/* COW: share page read-only, keep R|X|U|V, drop W, add M */
		uint64_t new_flags = (*pte & (PTE_R | PTE_X | PTE_U | PTE_V)) & ~PTE_W;

		if (mappages(new, va, pa, 1, new_flags | PTE_M) < 0)
			return -ENOMEM;

		/* Clear write on parent page too */
		*pte &= ~PTE_W;

		/* Both parent and child hold a reference */
		page_ref_inc(pg);
	}
	return 0;
}

int64_t sys_clone(void)
{
	struct proc *p = thiscpu()->proc;
	int flags = arg_int(0);
	uintptr_t child_stack = arg_ptr(1);
	uintptr_t parent_tidp = arg_ptr(3);
	uintptr_t child_tidp = arg_ptr(4);
	uintptr_t tls = arg_ptr(5);

	struct proc *np = alloc_proc();
	if (!np)
		return -ENOMEM;

	np->pid = alloc_pid();
	if (flags & CLONE_THREAD)
		np->tgid = p->tgid;		/* same thread group */
	else
		np->tgid = np->pid;		/* new process group */
	strncpy(np->comm, p->comm, sizeof(np->comm));
	np->lock = SPINLOCK_INITIALIZER(np->comm);

	np->kstack = buddy_alloc(PAGE_SIZE * 5); /* 4 stack + 1 guard */
	if (!np->kstack) {
		free_proc(np);
		return -ENOMEM;
	}
	/* Guard page at bottom; real stack starts at offset PAGE_SIZE. */
	*(u32 *)((u8 *)np->kstack + PAGE_SIZE) = 0xDEADBEEF;
	*(u32 *)((u8 *)np->kstack + PAGE_SIZE + 4) = 0xDEADBEEF;
	np->ctx.gp = (uintptr_t)&np->ktf;
	np->ctx.sstatus = SSTATUS_SIE;
	np->ctx.ra = (uintptr_t)usertrapret;

	np->pagetable = pagetable_create();
	if (!np->pagetable) {
		free_proc(np);
		return -ENOMEM;
	}

	if (flags & CLONE_VM) {
		/* share pagetable with parent (threads in same address space) */
		pagetable_destroy(np->pagetable);
		np->pagetable = p->pagetable;
	} else {
		/* full fork: copy parent's user memory */
		if (uvmcopy(p->pagetable, np->pagetable, 0, USER_TOP)) {
			free_proc(np);
			return -ENOMEM;
		}

		/* Duplicate parent's VMAs for the child so COW faults
		 * have valid VMA permission checks. */
		{
			struct list_head *vpos;
			list_for_each(vpos, &p->vma) {
				struct vma *pvma = list_entry(vpos, struct vma, list);
				struct vma *cvma = vma_create(pvma->start, pvma->length,
								pvma->perm, pvma->type);
				if (!cvma) {
					free_proc(np);
					return -ENOMEM;
				}
				if (vma_insert(np, cvma) < 0) {
					kfree(cvma);
					free_proc(np);
					return -ENOMEM;
				}
			}
		}

		np->stack_limit = p->stack_limit;

		uintptr_t tramp_pa = walkaddr(kpagetable, TRAMPOLINE);
		if (mappages(np->pagetable, TRAMPOLINE, tramp_pa, 1,
			     PTE_R | PTE_X | PTE_V)) {
			free_proc(np);
			return -ENOMEM;
		}

		uintptr_t sigtramp_pa = walkaddr(kpagetable, SIGNAL_TRAMPOLINE);
		if (mappages(np->pagetable, SIGNAL_TRAMPOLINE, sigtramp_pa, 1,
			     PTE_R | PTE_X | PTE_U | PTE_V)) {
			free_proc(np);
			return -ENOMEM;
		}
	}

	for (int i = 0; i < NSIG; i++)
		np->sighandlers[i] = p->sighandlers[i];
	np->sig_blocked = p->sig_blocked;
	np->sig_pending = 0;
	np->in_signal_handler = false;

	struct trapframe *ntf = kzalloc_page();
	if (!ntf) {
		free_proc(np);
		return -ENOMEM;
	}
	memcpy(ntf, p->tf, sizeof(struct trapframe));

	uintptr_t ntf_pa = (uintptr_t)ntf;
	if (mappages(np->pagetable, TRAPFRAME, ntf_pa, 1,
		     PTE_R | PTE_W | PTE_V)) {
		np->tf = ntf;	/* ensure free_proc can find and free it */
		free_proc(np);
		return -ENOMEM;
	}
	np->tf = ntf;
	if (child_stack)
		np->tf->sp = child_stack;
	np->tf->a0 = 0;
	np->tf->epc += 4;

	if (flags & CLONE_SETTLS)
		np->tf->tp = tls;

	u64 stack_top = (u64)np->kstack + PAGE_SIZE + KSTACK_SIZE;
	stack_top &= ~0xFULL;
	np->ctx.sp = stack_top;

	fd_table_free(np->fd_table);
	np->fd_table = NULL;
	if (flags & CLONE_FILES) {
		/* share fd table with parent */
		np->fd_table = p->fd_table;
	} else {
		np->fd_table = fd_table_dup(p->fd_table);
		if (!np->fd_table) {
			free_proc(np);
			return -ENOMEM;
		}
	}

	spinlock_acquire(&p->lock);
	np->parent = p;
	list_add_tail(&np->sibling, &p->children);
	spinlock_release(&p->lock);

	if (np->pwd)
		dentry_put(np->pwd);	// release root dentry acquired by alloc_proc
	np->pwd = p->pwd;
	if (np->pwd)
		dentry_get(np->pwd);

	np->state = PROC_RUNNABLE;
	enqueue_proc(r_tp(), np);


	if (flags & CLONE_CHILD_SETTID) {
		np->child_tidp = child_tidp;
		int pid = np->pid;
		copyout(np->pagetable, child_tidp, &pid, sizeof(pid));
	}

	if (flags & CLONE_PARENT_SETTID) {
		int pid = np->pid;
		copyout(np->pagetable, parent_tidp, &pid, sizeof(pid));
	}

	return np->pid;
}

struct elf_info {
	uintptr_t entry;
	uintptr_t min_va;
	uintptr_t max_va;
	uintptr_t phdr_va;
	uintptr_t interp_entry;
	uintptr_t interp_base;
	uintptr_t interp_phdr_va;
	int phnum;
	int interp_phnum;
	char interp_path[256];
	bool has_interp;
};

static int load_elf_segments(pagetable_t pagetable, struct file *f,
			     struct elf_info *info, uintptr_t load_base)
{
	struct elf64_ehdr ehdr;
	ssize_t nr = vfs_read(f, &ehdr, sizeof(ehdr));
	if (nr < (ssize_t)sizeof(ehdr)) {
		errorf("load_elf: read hdr nr=%d, i_size=%d, i_ino=%d",
		       (int)nr,
		       f->f_inode ? (int)f->f_inode->i_size : -1,
		       f->f_inode ? (int)f->f_inode->i_ino : -1);
		return -ENOEXEC;
	}



	if (ehdr.e_ident[0] != ELFMAG0 || ehdr.e_ident[1] != ELFMAG1 ||
	    ehdr.e_ident[2] != ELFMAG2 || ehdr.e_ident[3] != ELFMAG3)
		return -ENOEXEC;
	if (ehdr.e_ident[EI_CLASS] != ELFCLASS64)
		return -ENOEXEC;
	if (ehdr.e_ident[EI_DATA] != ELFDATA2LSB)
		return -ENOEXEC;
	if (ehdr.e_ident[EI_VERSION] != EV_CURRENT)
		return -ENOEXEC;
	if (ehdr.e_type != ET_EXEC && ehdr.e_type != ET_DYN)
		return -ENOEXEC;
	if (ehdr.e_machine != EM_RISCV)
		return -ENOEXEC;

	if (ehdr.e_type == ET_DYN && load_base == 0)
		load_base = 0x10000;

	info->entry = ehdr.e_entry + load_base;
	info->min_va = VM_END;
	info->max_va = 0;
	info->phnum = ehdr.e_phnum;
	info->phdr_va = 0;
	info->has_interp = false;


	for (int i = 0; i < ehdr.e_phnum; i++) {
		struct elf64_phdr phdr;
		vfs_lseek(f, ehdr.e_phoff + i * ehdr.e_phentsize, SEEK_SET);
		if (vfs_read(f, &phdr, sizeof(phdr)) < (ssize_t)sizeof(phdr))
			return -ENOEXEC;

		if (phdr.p_type == PT_INTERP) {
			if (phdr.p_filesz < sizeof(info->interp_path)) {
				vfs_lseek(f, phdr.p_offset, SEEK_SET);
				size_t n = phdr.p_filesz;
				if (vfs_read(f, info->interp_path, n) < (ssize_t)n)
					return -ENOEXEC;
				if (n > 0 && info->interp_path[n-1] == '\n')
					info->interp_path[n-1] = 0;
				else if (n < sizeof(info->interp_path) - 1)
					info->interp_path[n] = 0;
				info->has_interp = true;
			}
			continue;
		}

		if (phdr.p_type != PT_LOAD)
			continue;

		uintptr_t va_start = PAGE_ALIGN_DOWN(phdr.p_vaddr + load_base);
		uintptr_t va_end = PAGE_ALIGN_UP(phdr.p_vaddr + load_base + phdr.p_memsz);

		if (va_start < info->min_va)
			info->min_va = va_start;
		if (va_end > info->max_va)
			info->max_va = va_end;
		if (info->phdr_va == 0) {
			off_t ph_off = ehdr.e_phoff - (off_t)phdr.p_offset;
			if (ph_off >= 0 && ph_off < (off_t)phdr.p_filesz)
				info->phdr_va = phdr.p_vaddr + load_base + (u64)ph_off;
		}

		int perm = PTE_V | PTE_U;
		if (phdr.p_flags & PF_R)
			perm |= PTE_R;
		if (phdr.p_flags & PF_W)
			perm |= PTE_W;
		if (phdr.p_flags & PF_X)
			perm |= PTE_X;

		size_t npages = (va_end - va_start) / PAGE_SIZE;
		for (size_t j = 0; j < npages; j++) {
			uintptr_t va = va_start + j * PAGE_SIZE;
			pte_t *existing = va2pte(pagetable, va, false);
			if (existing && (*existing & PTE_M)) {
				kfree_page((void *)PTE2PA(*existing));
				*existing = 0;
				}
			void *page = kzalloc_page();
			if (!page) {
				return -ENOMEM;
			}

			uintptr_t seg_va = phdr.p_vaddr + load_base;
			uintptr_t data_start = (va > seg_va)
						       ? va
						       : seg_va;
			uintptr_t data_end =
			    (va + PAGE_SIZE < seg_va + phdr.p_filesz)
				? (va + PAGE_SIZE)
				: (seg_va + phdr.p_filesz);
			if (data_end > data_start) {
				size_t copy_len = data_end - data_start;
				off_t file_offset =
				    phdr.p_offset + (data_start - seg_va);
				vfs_lseek(f, file_offset, SEEK_SET);
				vfs_read(f,
					 (void *)((uintptr_t)page +
						  (data_start - va)),
					 copy_len);
			}

			if (mappages(pagetable, va, (uintptr_t)page, 1,
				     perm | PTE_M)) {
				kfree_page(page);
				return -ENOMEM;
			}
		}
	}
	return 0;
}

/* ── Linux 5.10 style aux vector entries ── */
#define AT_NULL     0
#define AT_PHDR     3
#define AT_PHENT    4
#define AT_PHNUM    5
#define AT_PAGESZ   6
#define AT_BASE     7
#define AT_FLAGS    8
#define AT_ENTRY    9
#define AT_UID     11
#define AT_EUID    12
#define AT_GID     13
#define AT_EGID    14
#define AT_PLATFORM 15
#define AT_SECURE  23
#define AT_RANDOM  25
#define AT_EXECFN  31

/*
 * setup_arg_pages — ensure user stack pages are mapped.
 * Linux 5.10: setup_arg_pages(bprm, ...) in fs/exec.c
 */
static int setup_arg_pages(pagetable_t pagetable, uintptr_t stack_top)
{
	/*
	 * Map the user stack: stack_top - USTACK_SIZE  →  stack_top.
	 * Also ensure the initial stack frame page (stack_top - PAGE_SIZE)
	 * and one growth page below it are covered.
	 */
	uintptr_t base = stack_top - USTACK_SIZE;
	uintptr_t init_page = PAGE_ALIGN_DOWN(stack_top - PAGE_SIZE);
	if (init_page < base)
		base = init_page;
	/* one more page below sp for stack growth */
	if (base > init_page - PAGE_SIZE)
		base = init_page - PAGE_SIZE;

	int perm = PTE_R | PTE_W | PTE_U | PTE_V | PTE_M;
	for (uintptr_t va = base; va < stack_top; va += PAGE_SIZE) {
		pte_t *pte = va2pte(pagetable, va, false);
		if (pte && (*pte & PTE_M))
			continue;
		void *page = kzalloc_page();
		if (!page)
			return -ENOMEM;
		if (mappages(pagetable, va, (uintptr_t)page, 1, perm)) {
			kfree_page(page);
			return -ENOMEM;
		}
	}
	return 0;
}

/*
 * create_elf_tables — build argc/argv/envp/auxv on the user stack.
 * Linux 5.10: create_elf_tables() in fs/binfmt_elf.c
 *
 * Layout (high→low address):
 *   [strings: argv, envp, AT_RANDOM(16), AT_PLATFORM, AT_EXECFN]
 *   [auxv pairs: AT_xxx, value ...]
 *   [AT_NULL pair]
 *   [NULL envp terminator]
 *   [envp pointers]
 *   [NULL argv terminator]
 *   [argv pointers]
 *   [argc]
 *   ← sp (16-byte aligned)
 */
static uintptr_t create_elf_tables(pagetable_t pagetable,
				   int argc, u8 argv_saved[][128],
				   int envc, u8 envp_saved[][128],
				   struct elf_info *info, uintptr_t interp_base,
				   const char *path, uintptr_t stack_top)
{
	/* allocate a full page for stack construction */
	u8 *kbuf = kzalloc_page();
	if (!kbuf)
		return stack_top;

	u8 *p = kbuf + PAGE_SIZE;	/* build top-down */
	u8 *buf_end = kbuf + PAGE_SIZE;

	/* ── push macros (top-down, like Linux put_user) ── */
#define PUSH_BYTES(src, n) do { p -= (n); memcpy(p, (src), (n)); } while(0)
#define PUSH_U64(val)      do { p -= 8; *(u64 *)(p) = (u64)(val); } while(0)

	/* ── 1. AT_RANDOM: 16 zero bytes ── */
	u8 zero16[16] = {0};
	PUSH_BYTES(zero16, 16);
	uintptr_t rand_bufpos = (uintptr_t)p;

	/* ── 2. AT_PLATFORM ── */
	PUSH_BYTES("riscv64", 8);
	uintptr_t plat_bufpos = (uintptr_t)p;

	/* ── 3. AT_EXECFN ── */
	size_t plen = strlen(path) + 1;
	PUSH_BYTES(path, plen);
	uintptr_t exec_bufpos = (uintptr_t)p;

	/* ── 4. envp strings (pushed in reverse) ── */
	uintptr_t envp_bufpos[32] = {0};
	for (int i = envc - 1; i >= 0; i--) {
		size_t n = strlen((char *)envp_saved[i]) + 1;
		PUSH_BYTES(envp_saved[i], n);
		envp_bufpos[i] = (uintptr_t)p;
	}

	/* ── 5. argv strings (pushed in reverse) ── */
	uintptr_t argv_bufpos[32] = {0};
	for (int i = argc - 1; i >= 0; i--) {
		size_t n = strlen((char *)argv_saved[i]) + 1;
		PUSH_BYTES(argv_saved[i], n);
		argv_bufpos[i] = (uintptr_t)p;
	}

	/* ── 6. compute used size & user-space sp ── */
	size_t str_used = (size_t)(buf_end - p);

	/*
	 * Exact table layout (every slot = 8 bytes):
	 *   argc(1) + argv[argc] + NULL + envp[envc] + NULL
	 *   + auxv(15 pairs + AT_NULL = 32 slots)
	 */
	size_t table_slots = (size_t)(1 + argc + 1 + envc + 1 + 32);
	size_t table_bytes = table_slots * 8;

	/*
	 * Place stack image one page below stack_top so that:
	 *  - stack data lands in the top page of mapped region
	 *  - musl has room to grow the stack downward
	 * setup_arg_pages maps 8 pages (USTACK_SIZE), so sp is
	 * safely within the mapped range.
	 */
	uintptr_t sp = stack_top - PAGE_SIZE;
	sp &= ~0xFULL;	/* 16-byte align */

	/* offset from sp to start of pointer table */
	uintptr_t data_off = sp;

	/* helper: convert buffer position → user-space address */
#define USR_ADDR(bufpos) ((uintptr_t)(data_off + ((bufpos) - (uintptr_t)kbuf)))

	/* pre-compute user-space addresses */
	uintptr_t argv_usr[32], envp_usr[32];
	for (int i = 0; i < argc; i++)
		argv_usr[i] = USR_ADDR(argv_bufpos[i]);
	for (int i = 0; i < envc; i++)
		envp_usr[i] = USR_ADDR(envp_bufpos[i]);
	uintptr_t rand_usr  = USR_ADDR(rand_bufpos);
	uintptr_t plat_usr  = USR_ADDR(plat_bufpos);
	uintptr_t exec_usr  = USR_ADDR(exec_bufpos);

	/* ── 7. Now build the pointer/auxv table bottom-up into kbuf[0..str_used) ── */
	u64 *wp = (u64 *)kbuf;
	*wp++ = (u64)argc;
	for (int i = 0; i < argc; i++)
		*wp++ = argv_usr[i];
	*wp++ = 0;	/* argv NULL */
	for (int i = 0; i < envc; i++)
		*wp++ = envp_usr[i];
	*wp++ = 0;	/* envp NULL */

	/* auxv table */
	*wp++ = AT_PHDR;	*wp++ = info->phdr_va;
	*wp++ = AT_PHENT;	*wp++ = sizeof(struct elf64_phdr);
	*wp++ = AT_PHNUM;	*wp++ = info->phnum;
	*wp++ = AT_PAGESZ;	*wp++ = PAGE_SIZE;
	*wp++ = AT_BASE;	*wp++ = interp_base;
	*wp++ = AT_FLAGS;	*wp++ = 0;
	*wp++ = AT_ENTRY;	*wp++ = info->entry;
	*wp++ = AT_UID;		*wp++ = 0;
	*wp++ = AT_EUID;	*wp++ = 0;
	*wp++ = AT_GID;		*wp++ = 0;
	*wp++ = AT_EGID;	*wp++ = 0;
	*wp++ = AT_SECURE;	*wp++ = 0;
	*wp++ = AT_PLATFORM;	*wp++ = plat_usr;
	*wp++ = AT_RANDOM;	*wp++ = rand_usr;
	*wp++ = AT_EXECFN;	*wp++ = exec_usr;
	*wp++ = AT_NULL;	*wp++ = 0;

	/* ── 8. verify no overlap between table (bottom-up) and strings (top-down) ── */
	if (table_bytes + str_used > PAGE_SIZE)
		panic("create_elf_tables: buffer overflow table=%zu str=%zu",
		      table_bytes, str_used);

	/* ── 9. copyout: strings first (at sp + table_bytes), then table (at sp) ── */
	copyout(pagetable, sp, kbuf, table_bytes);
	copyout(pagetable, sp + table_bytes, p, str_used);

	kfree_page(kbuf);
	return sp;

#undef PUSH_BYTES
#undef PUSH_U64
#undef USR_ADDR
}

/*
 * sys_execve — Linux 5.10 refactored version.
 *
 *  1. fetch path + argv (and envp) from user space
 *  2. vfs_open + load_elf_segments (main ELF + optional PT_INTERP)
 *  3. setup_arg_pages (ensure user stack is mapped)
 *  4. create_elf_tables (build argc/argv/envp/auxv stack image)
 *  5. set trapframe: epc, sp, a0, a1
 */
int64_t sys_execve(void)
{
	struct proc *p = thiscpu()->proc;

	/* ── 1. fetch path ── */
	char path[256];
	int err = fetch_str(path, 0, sizeof(path));
	if (err < 0)
		return err;

	/* ── 2. copy argv from user space ── */
	uintptr_t argv_va = arg_ptr(1);
	int argc = 0;
	u8 argv_saved[32][128];

	if (argv_va && argv_va < USER_TOP) {
		u64 raw_ptrs[32];
		int max_safe = (int)(USER_TOP - argv_va) / (int)sizeof(u64);
		if (max_safe > 32) max_safe = 32;
		if (max_safe > 0 &&
		    copyin(p->pagetable, raw_ptrs, argv_va,
			   sizeof(u64) * max_safe) == 0) {
			while (argc < max_safe && raw_ptrs[argc] != 0) {
				err = copyinstr(p->pagetable,
						(char *)argv_saved[argc],
						raw_ptrs[argc], 127);
				if (err < 0) {
					printf("ARGCOPY err=%d argc=%d ptr=%lx\n",
					       err, argc, raw_ptrs[argc]);
					break;
				}
				argv_saved[argc][127] = 0;
				argc++;
			}
		}
	}

	if (argc == 0) {
		memcpy(argv_saved[0], path, strlen(path) + 1);
		argc = 1;
	}

	/* ── 3. copy envp from user space ── */
	uintptr_t envp_va = arg_ptr(2);
	int envc = 0;
	u8 envp_saved[32][128];

	if (envp_va && envp_va < USER_TOP) {
		u64 raw_ptrs[32];
		int max_safe = (int)(USER_TOP - envp_va) / (int)sizeof(u64);
		if (max_safe > 32) max_safe = 32;
		if (max_safe > 0 &&
		    copyin(p->pagetable, raw_ptrs, envp_va,
			   sizeof(u64) * max_safe) == 0) {
			while (envc < max_safe && raw_ptrs[envc] != 0) {
				err = copyinstr(p->pagetable,
						(char *)envp_saved[envc],
						raw_ptrs[envc], 127);
				if (err < 0)
					break;
				envp_saved[envc][127] = 0;
				envc++;
			}
		}
	}

		/* ── 4. open ELF ── */
	struct file *f;
	if (path[0] == '/') {
		/* absolute path: resolve from root */
		f = vfs_open(path, 0);
	} else {
		/* relative path: resolve from CWD */
		struct dentry *d = vfs_path_lookup(p->pwd, path, 0);
		if (!d || (unsigned long)d >= (unsigned long)-MAX_ERRNO) {
			f = (struct file *)d;
		} else if (!d->d_inode) {
			dentry_put(d);
			f = PTR(ENOENT);
		} else {
			f = file_open(d, 0);
		}
	}
	if (!f || (unsigned long)f >= (unsigned long)-MAX_ERRNO) {
		errorf("execve: open FAIL %s -> %p", path, f);
		return -ENOENT;
	}

	/* ── 4.5. free old user memory ── */
	{
		struct list_head *vpos, *vn;
		list_for_each_safe(vpos, vn, &p->vma) {
			struct vma *vma = list_entry(vpos, struct vma, list);
			vma_unmap_pages(p, vma->start, vma->length);
			list_del(&vma->list);
			kfree(vma);
		}
	}
	sfence_vma();

	/* ── 5. load ELF segments ── */
	struct elf_info info;
	memset(&info, 0, sizeof(info));

	if (load_elf_segments(p->pagetable, f, &info, 0)) {
		vfs_close(f);
		errorf("execve: load FAIL %s", path);
		return -ENOEXEC;
	}
	vfs_close(f);


	/* ── 6. load interpreter (PT_INTERP) ── */
	uintptr_t interp_base = 0;
	if (info.has_interp) {
		/* interpreter paths are always absolute */
			/* remap to /glibc/lib/ (only place ld.so exists on disk) */
			const char *interp_path = info.interp_path;
			if (strcmp(interp_path, "/lib/ld-linux-riscv64-lp64d.so.1") == 0)
				interp_path = "/glibc/lib/ld-linux-riscv64-lp64d.so.1";
			struct file *ifile = vfs_open(interp_path, 0);
		if (ifile && (unsigned long)ifile < (unsigned long)-MAX_ERRNO) {
			struct elf_info iinfo;
			memset(&iinfo, 0, sizeof(iinfo));
			interp_base = 0x70000000;
			if (load_elf_segments(p->pagetable, ifile, &iinfo,
					      interp_base) == 0) {
				info.interp_entry = iinfo.entry;
				info.interp_base = interp_base;
				info.interp_phdr_va = iinfo.phdr_va;
				info.interp_phnum = iinfo.phnum;
			} else {
				interp_base = 0;
			}
			vfs_close(ifile);
		}
	}

	/* ── 7. setup_arg_pages (Linux 5.10 style) ── */
	/* Simple ASLR: randomize user stack top by up to 32 KB. */
	uint64_t rand_stack = (r_time() & 0x7FFF) & ~0xFULL;
	uintptr_t stack_top = USER_TOP - rand_stack;
	if (setup_arg_pages(p->pagetable, stack_top) < 0)
		return -ENOMEM;


	/* ── 8. create_elf_tables ── */
	uintptr_t sp = create_elf_tables(p->pagetable,
					 argc, argv_saved,
					 envc, envp_saved,
					 &info, interp_base, path, stack_top);

	/* ── 9. set trapframe for user-space entry ── */
	p->tf->epc = (interp_base && info.has_interp) ? info.interp_entry
						       : info.entry;
	p->tf->sp = sp;
	p->tf->a0 = argc;
	p->tf->a1 = sp + 8;	/* argv pointer = word after argc on stack */

	/* ── 10. create VMA entries for new image ── */
	if (info.max_va > info.min_va) {
		struct vma *load_vma = vma_create(
		    info.min_va, info.max_va - info.min_va,
		    PTE_R | PTE_W | PTE_X, VMA_ANON);
		if (load_vma)
			vma_insert(p, load_vma);
	}
	{
		/* Stack VMA: stack_top - USTACK_SIZE .. stack_top.
		 * One unmapped guard page lives right below the VMA start.
		 * stack_limit is the absolute floor (8 MB max stack). */
		struct vma *stack_vma = vma_create(
		    stack_top - USTACK_SIZE, USTACK_SIZE,
		    PTE_R | PTE_W, VMA_STACK);
		if (stack_vma)
			vma_insert(p, stack_vma);
		p->stack_limit = USER_TOP - (8 * 1024 * 1024);
	}

	/* ── 11. reset signal handlers ── */
	for (int i = 0; i < NSIG; i++)
		p->sighandlers[i] = (void (*)(int))0;
	p->sig_blocked = 0;
	p->sig_pending = 0;

	return 0;
}

/*
 * sys_wait4: wait for a child process to exit.
 * Iteration over p->children is done without holding p->lock here;
 * list removal of the sibling node is performed by free_proc() under
 * p->parent->lock internally.
 */
int64_t sys_wait4(void)
{
	struct proc *p = thiscpu()->proc;
	int target_pid = arg_int(0);
	uintptr_t status_va = arg_ptr(1);
	int options = arg_int(2);

	while (1) {
		struct list_head *pos, *n;
		list_for_each_safe(pos, n, &p->children)
		{
			struct proc *child =
			    list_entry(pos, struct proc, sibling);
			if (child->state == PROC_ZOMBIE &&
			    (target_pid == -1 || target_pid == child->pid)) {
				int pid = child->pid;
				int exit_code = child->exit_code;
				if (status_va) {
					if (copyout(p->pagetable, status_va,
						    &exit_code,
						       sizeof(exit_code))) {
						free_proc(child);
						return -EFAULT;
					}
				}
				free_proc(child);
				// errorf("wait4: pid=%d returning child pid=%d",
				//        p->pid, pid);
				return pid;
			}
		}

		if (list_empty(&p->children))
			return -ECHILD;

		if (options & 1) /* WNOHANG */
			return 0;

		// errorf("wait4: pid=%d sleeping on chan=%p",
		//        p->pid, p);

		/* Save trapframe checksum for pid=2 before sleeping.
		 * Any write to the trapframe page will change the checksum. */
		u32 tf_cksum = 0;
		if (p->pid == 2 && p->tf)
			for (int i = 0; i < 256; i++)
				tf_cksum += ((u8 *)p->tf)[i];

		p->state = PROC_SLEEPING;
		p->chan = p;
		sched_yield();

		/* Verify trapframe integrity after waking */
		if (p->pid == 2 && p->tf) {
			u32 ck = 0;
			for (int i = 0; i < 256; i++)
				ck += ((u8 *)p->tf)[i];
			if (ck != tf_cksum)
				panic("TRAPFRAME OVERWRITTEN during sleep! "
				      "cksum before=%x after=%x",
				      tf_cksum, ck);
		}

		// errorf("wait4: pid=%d woke up", p->pid);
	}
}

void sys_exit(void)
{
	struct proc *p = thiscpu()->proc;
	int status = arg_int(0);
	kthread_exit(status);
}

void sys_exit_group(void)
{
	int exit_code = arg_int(0);
	struct proc *p = thiscpu()->proc;
	pid_t tgid = p->tgid;

	/* Kill all threads in the same thread group */
	spinlock_acquire(&proc_list_lock);
	struct list_head *pos;
	list_for_each(pos, &proc_list) {
		struct proc *t = list_entry(pos, struct proc, proc_list);
		if (t != p && t->tgid == tgid && t->state != PROC_ZOMBIE && t->state != PROC_UNUSED) {
			spinlock_acquire(&t->lock);
			t->sig_pending |= (1ULL << SIGKILL);
			if (t->state == PROC_SLEEPING) {
				t->state = PROC_RUNNABLE;
				enqueue_proc(r_tp(), t);
			}
			spinlock_release(&t->lock);
		}
	}
	spinlock_release(&proc_list_lock);

	kthread_exit(exit_code);
}

int64_t sys_getpid(void)
{
	return thiscpu()->proc->tgid;
}

int64_t sys_getppid(void)
{
	struct proc *p = thiscpu()->proc;
	if (p->parent)
		return p->parent->pid;
	return 0;
}

int64_t sys_getcwd(void)
{
	struct proc *p = thiscpu()->proc;
	uintptr_t ubuf = arg_ptr(0);
	size_t size = arg_size(1);

	if (size < 2 || ubuf < USER_BASE)
		return -EINVAL;

	struct dentry *dentry = p->pwd;
	if (!dentry)
		return -ENOENT;

	dentry_get(dentry);

	int depth = 0;
	struct dentry *d = dentry;
	while (d && d->d_parent && d != d->d_parent) {
		depth++;
		d = d->d_parent;
	}

	if (depth > 63) {
		dentry_put(dentry);
		return -ENAMETOOLONG;
	}

	const char *components[64];
	d = dentry;
	for (int i = depth - 1; i >= 0; i--) {
		components[i] = d->d_name.name;
		d = d->d_parent;
	}

	char path[PATH_MAX];
	int off = 0;
	path[off++] = '/';
	for (int i = 0; i < depth; i++) {
		int len = 0;
		while (components[i][len])
			len++;
		if (off + len + 1 > PATH_MAX) {
			dentry_put(dentry);
			return -ENAMETOOLONG;
		}
		if (i > 0)
			path[off++] = '/';
		memcpy(path + off, components[i], len);
		off += len;
	}
	path[off] = '\0';

	dentry_put(dentry);

	off++;
	if ((size_t)off > size)
		return -ERANGE;

	return copyout(p->pagetable, ubuf, path, off) ? -EFAULT : off;
}

int64_t sys_chdir(void)
{
	struct proc *p = thiscpu()->proc;
	char path[256];
	int err = fetch_str(path, 0, sizeof(path));
	if (err < 0)
		return err;

	struct dentry *d = vfs_path_lookup(p->pwd, path, 0);
	if (!d || (unsigned long)d >= (unsigned long)-MAX_ERRNO)
		return -ENOENT;
	if (!d->d_inode || !S_ISDIR(d->d_inode->i_mode)) {
		dentry_put(d);
		return -ENOTDIR;
	}

	dentry_put(p->pwd);
	p->pwd = d;
	/* vfs_path_lookup already bumped d->d_refcnt; no extra get needed */
	return 0;
}

int64_t sys_brk(void)
{
	struct proc *p = thiscpu()->proc;
	uintptr_t new_brk = arg_ptr(0);

	if (new_brk == 0)
		return p->brk;

	uintptr_t old_brk = p->brk;

	if (new_brk > old_brk) {
		uintptr_t va_start = PAGE_ALIGN_UP(old_brk);
		uintptr_t va_end = PAGE_ALIGN_UP(new_brk);

		if (va_end > USER_TOP)
			return old_brk;

		/* Locate the existing heap VMA (anon, writable). */
		struct vma *heap = NULL;
		if (old_brk > 0) {
			heap = vma_find(p, old_brk - 1);
			if (heap && (heap->type != VMA_ANON ||
				    (heap->perm & (PTE_R | PTE_W)) !=
					(PTE_R | PTE_W)))
				heap = NULL;
		}

		if (!heap) {
			/* First grow: create a lazy heap VMA. */
			heap = vma_create(va_start, va_end - va_start,
					  PTE_R | PTE_W | PTE_U, VMA_ANON);
			if (!heap)
				return old_brk;
			if (vma_insert(p, heap) < 0) {
				kfree(heap);
				return old_brk;
			}
		} else {
			/* Extend the heap VMA, checking for overlap. */
			uintptr_t new_heap_end = va_end;
			if (new_heap_end > heap->start + heap->length) {
				struct vma *v;
				list_for_each_entry(v, &p->vma, list)
				{
					if (v->start > heap->start &&
					    new_heap_end > v->start)
						return old_brk;
				}
				heap->length = new_heap_end - heap->start;
			}
		}
	} else if (new_brk < old_brk) {
		uintptr_t va_start = PAGE_ALIGN_UP(new_brk);
		uintptr_t va_end = PAGE_ALIGN_UP(old_brk);
		if (va_start < va_end)
			unmappages(p->pagetable, va_start,
				   (va_end - va_start) / PAGE_SIZE);

		/* Shrink the heap VMA. */
		if (old_brk > 0) {
			struct vma *heap = vma_find(p, old_brk - 1);
			if (heap && heap->type == VMA_ANON) {
				uintptr_t keep_end = PAGE_ALIGN_UP(new_brk);
				if (keep_end <= heap->start)
					vma_destroy(heap);
				else if (keep_end < heap->start + heap->length)
					heap->length = keep_end - heap->start;
			}
		}
	}

	p->brk = new_brk;
	return new_brk;
}

int64_t sys_nanosleep(void)
{
	struct timespec {
		u64 tv_sec;
		u64 tv_nsec;
	} req;
	uintptr_t req_va = arg_ptr(0);
	uintptr_t rem_va = arg_ptr(1);

	if (!req_va || copyin(thiscpu()->proc->pagetable, &req, req_va,
			       sizeof(req)) < 0)
		return -1;

	u64 ticks = req.tv_sec * TIMER_IRQ_HZ +
		    req.tv_nsec * TIMER_IRQ_HZ / 1000000000ULL;
	if (ticks == 0)
		ticks = 1;

	struct proc *p = thiscpu()->proc;
	p->wakeup_tick = tick() + ticks;
	p->chan = p;
	p->state = PROC_SLEEPING;
	sched_yield();
	p->chan = NULL;

	if (rem_va) {
		u64 zero[2] = {0, 0};
		copyout(p->pagetable, rem_va, zero, sizeof(zero));
	}
	return 0;
}

int64_t sys_gettimeofday(void)
{
	uintptr_t tv_va = arg_ptr(0);
	if (tv_va && tv_va < USER_TOP) {
		u64 ticks = r_time();
		u64 tv[2];
		tv[0] = ticks / TIMEBASE_FREQ;           /* seconds */
		tv[1] = (ticks % TIMEBASE_FREQ) * 1000000ULL / TIMEBASE_FREQ; /* usec */
		copyout(thiscpu()->proc->pagetable, tv_va, tv, sizeof(tv));
	}
	return 0;
}

int64_t sys_times(void)
{
	uintptr_t buf_va = arg_ptr(0);
	if (buf_va && buf_va < USER_TOP) {
		u64 tms[4] = {0, 0, 0, 0};
		copyout(thiscpu()->proc->pagetable, buf_va, tms, sizeof(tms));
	}
	return 0;
}

int64_t sys_set_tid_address(void)
{
	uintptr_t tidptr = arg_ptr(0);
	struct proc *p = thiscpu()->proc;
	p->child_tidp = tidptr;
	return p->pid;
}

int64_t sys_set_robust_list(void)
{
	/* Accept the robust list address but don't process it yet.
	 * A full implementation would walk the list on thread exit
	 * and call futex(FUTEX_WAKE) on each locked mutex. */
	return 0;
}
