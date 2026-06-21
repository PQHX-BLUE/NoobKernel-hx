#pragma once

#include <hal/riscv.h>
#include <hal/sbi.h>
#include <misc/stddef.h>

#define ARCH_STATUS_IRQ_ENABLE SSTATUS_SIE
#define ARCH_IRQ_EXTERNAL_ENABLE SIE_SEIE
#define ARCH_IRQ_TIMER_ENABLE SIE_STIE
#define ARCH_IRQ_SOFTWARE_ENABLE SIE_SSIE

static inline u64 arch_hart_id(void)
{
	return r_tp();
}

static inline u64 arch_cpu_id(void)
{
	return r_tp();
}

static inline void arch_cpu_id_write(u64 id)
{
	w_tp(id);
}

static inline void arch_kernel_tls_write(uintptr_t ptr)
{
	w_gp(ptr);
}

static inline u64 arch_irq_state_read(void)
{
	return r_sstatus();
}

static inline void arch_irq_state_write(u64 state)
{
	w_sstatus(state);
}

static inline u64 arch_irq_mask_read(void)
{
	return r_sie();
}

static inline void arch_irq_mask_write(u64 mask)
{
	w_sie(mask);
}

static inline void arch_trap_vector_write(uintptr_t vector)
{
	w_stvec((u64)vector);
}

static inline u64 arch_fault_addr_read(void)
{
	return r_stval();
}

static inline void arch_wait_for_interrupt(void)
{
	asm volatile("wfi");
}

static inline u64 arch_time_read(void)
{
	return r_time();
}

static inline void arch_shutdown(void)
{
	sbi_shutdown();
}

static inline void arch_spin_hint(void)
{
	asm volatile("nop");
}

static inline void arch_mb(void)
{
	__asm__ __volatile__("fence rw,rw" ::: "memory");
}

static inline void arch_rmb(void)
{
	__asm__ __volatile__("fence r,r" ::: "memory");
}

static inline void arch_wmb(void)
{
	__asm__ __volatile__("fence w,w" ::: "memory");
}
