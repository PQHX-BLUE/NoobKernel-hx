#pragma once

#include <hal/riscv.h>
#include <misc/stddef.h>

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
