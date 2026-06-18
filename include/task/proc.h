#pragma once

#include <misc/list.h>
#include <misc/stddef.h>
#include <sync/spinlock.h>
#include <ipc/signal.h>

struct fd_table;
struct dentry;

struct trapframe {
	/*   0 */ u64 kernel_satp;
	/*   8 */ u64 kernel_sp;
	/*  16 */ u64 kernel_trap;
	/*  24 */ u64 epc;
	/*  32 */ u64 kernel_hartid;
	/*  40 */ u64 ra;
	/*  48 */ u64 sp;
	/*  56 */ u64 gp;
	/*  64 */ u64 tp;
	/*  72 */ u64 t0;
	/*  80 */ u64 t1;
	/*  88 */ u64 t2;
	/*  96 */ u64 s0;
	/* 104 */ u64 s1;
	/* 112 */ u64 a0;
	/* 120 */ u64 a1;
	/* 128 */ u64 a2;
	/* 136 */ u64 a3;
	/* 144 */ u64 a4;
	/* 152 */ u64 a5;
	/* 160 */ u64 a6;
	/* 168 */ u64 a7;
	/* 176 */ u64 s2;
	/* 184 */ u64 s3;
	/* 192 */ u64 s4;
	/* 200 */ u64 s5;
	/* 208 */ u64 s6;
	/* 216 */ u64 s7;
	/* 224 */ u64 s8;
	/* 232 */ u64 s9;
	/* 240 */ u64 s10;
	/* 248 */ u64 s11;
	/* 256 */ u64 t3;
	/* 264 */ u64 t4;
	/* 272 */ u64 t5;
	/* 280 */ u64 t6;
};

/* ── clone flags ── */
#define CLONE_VM             0x00000100
#define CLONE_FS             0x00000200
#define CLONE_FILES          0x00000400
#define CLONE_SIGHAND        0x00000800
#define CLONE_VFORK          0x00004000
#define CLONE_PARENT         0x00008000
#define CLONE_THREAD         0x00010000
#define CLONE_SETTLS         0x00080000
#define CLONE_PARENT_SETTID   0x00100000
#define CLONE_CHILD_CLEARTID 0x00200000
#define CLONE_CHILD_SETTID   0x01000000

#define PROC_UNUSED 0
#define PROC_IDLE 1
#define PROC_RUNNABLE 2
#define PROC_RUNNING 3
#define PROC_SLEEPING 4
#define PROC_ZOMBIE 5

struct context {
	u64 ra;
	u64 sp;
	u64 gp;

	// callee-saved
	u64 s0;
	u64 s1;
	u64 s2;
	u64 s3;
	u64 s4;
	u64 s5;
	u64 s6;
	u64 s7;
	u64 s8;
	u64 s9;
	u64 s10;
	u64 s11;

	// CSR
	u64 sstatus;
};

struct ktrapframe {
	u64 sepc;
	u64 sstatus;
	u64 scause;

	u64 ra;
	u64 sp;
	u64 gp;
	u64 tp;
	u64 t0;
	u64 t1;
	u64 t2;
	u64 s0;
	u64 s1;
	u64 a0;
	u64 a1;
	u64 a2;
	u64 a3;
	u64 a4;
	u64 a5;
	u64 a6;
	u64 a7;
	u64 s2;
	u64 s3;
	u64 s4;
	u64 s5;
	u64 s6;
	u64 s7;
	u64 s8;
	u64 s9;
	u64 s10;
	u64 s11;
	u64 t3;
	u64 t4;
	u64 t5;
	u64 t6;
};

struct proc {
	char comm[16];
	pid_t pid;
	pid_t tgid;

	pagetable_t pagetable;
	struct list_head vma;
	u64 brk;
	uintptr_t stack_limit;

	struct context ctx;
	struct ktrapframe ktf;
	struct trapframe *tf;
	void *kstack;

	int state;
	struct list_head runq;

	struct proc *parent;
	struct list_head children;
	struct list_head sibling;

	struct fd_table *fd_table;
	struct dentry *pwd;

	spinlock_t lock;

	void *chan;
	u64 wakeup_tick;
	int exit_code;
	uintptr_t child_tidp;
	struct list_head proc_list;

	u64 sig_pending;
	u64 sig_blocked;
	void (*sighandlers[NSIG])(int);
	struct trapframe saved_tf;
	bool in_signal_handler;
};

extern struct list_head proc_list;
extern spinlock_t proc_list_lock;

struct cpu {
	struct proc *proc;
	struct proc idle;
	u64 intr_state;
	int intr_depth;
	bool need_resched;
	u8 idle_stack[IDLE_STACK_SIZE] __attribute__((aligned(16)));
};

void init_cpu(u64 id);
struct cpu *thiscpu();

pid_t alloc_pid();
struct proc *alloc_proc();
void free_proc(struct proc *p);
void reparent_to_init(struct proc *p);
void check_and_deliver_signal(struct proc *p);
