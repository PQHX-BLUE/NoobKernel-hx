#pragma once

#include <hal/riscv.h>
#include <misc/stddef.h>

struct trapframe {
	u64 kernel_satp;
	u64 kernel_sp;
	u64 kernel_trap;
	u64 epc;
	u64 kernel_hartid;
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

enum Exception {
	InstructionMisaligned = 0,
	InstructionAccessFault = 1,
	IllegalInstruction = 2,
	Breakpoint = 3,
	LoadMisaligned = 4,
	LoadAccessFault = 5,
	StoreMisaligned = 6,
	StoreAccessFault = 7,
	UserEnvCall = 8,
	SupervisorEnvCall = 9,
	MachineEnvCall = 11,
	InstructionPageFault = 12,
	LoadPageFault = 13,
	StorePageFault = 15,
};

enum Interrupt {
	UserSoft = 0,
	SupervisorSoft,
	UserTimer = 4,
	SupervisorTimer,
	UserExternal = 8,
	SupervisorExternal,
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
	return r_scause();
}

static inline uintptr_t arch_exception_pc_read(void)
{
	return r_sepc();
}

static inline void arch_user_return_prepare(uintptr_t epc)
{
	u64 status = r_sstatus();

	status &= ~SSTATUS_SPP;
	status |= SSTATUS_SPIE;
	status &= ~SSTATUS_SIE;

	w_sstatus(status);
	w_sepc(epc);
}
