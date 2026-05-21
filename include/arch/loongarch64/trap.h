#pragma once

#include <misc/stddef.h>

struct trapframe {
	u64 regs[32];
	u64 era;
	u64 prmd;
};

struct ktrapframe {
	u64 era;
	u64 prmd;
	u64 estat;
	u64 regs[32];
};

enum Exception {
	IllegalInstruction = 0xd,
	LoadPageFault = 0x1,
	StorePageFault = 0x2,
	UserEnvCall = 0xb,
};

enum Interrupt {
	SupervisorSoft = 0,
	SupervisorTimer = 11,
	SupervisorExternal = 12,
};

static inline bool arch_trap_cause_is_interrupt(u64 cause)
{
	return (cause & (1ULL << 63)) != 0;
}

static inline int arch_trap_interrupt_id(u64 cause)
{
	return cause & 0x3FF;
}

static inline u64 arch_trap_cause_read(void)
{
	return 0;
}

static inline uintptr_t arch_exception_pc_read(void)
{
	return 0;
}

static inline void arch_user_return_prepare(uintptr_t epc)
{
	(void)epc;
}
