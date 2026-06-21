#pragma once

#include <misc/stddef.h>

#define ARCH_STATUS_IRQ_ENABLE (1ULL << 2)
#define ARCH_IRQ_EXTERNAL_ENABLE (1ULL << 0)
#define ARCH_IRQ_TIMER_ENABLE (1ULL << 1)
#define ARCH_IRQ_SOFTWARE_ENABLE (1ULL << 2)

static inline u64 arch_hart_id(void)
{
	u64 id;
	asm volatile("cpucfg %0, %1" : "=r"(id) : "r"(0));
	return id;
}

static inline u64 arch_cpu_id(void)
{
	u64 id;
	asm volatile("move %0, $tp" : "=r"(id));
	return id;
}

static inline void arch_cpu_id_write(u64 id)
{
	asm volatile("move $tp, %0" : : "r"(id));
}

static inline void arch_kernel_tls_write(uintptr_t ptr)
{
	asm volatile("move $r21, %0" : : "r"(ptr));
}

static inline u64 arch_irq_state_read(void)
{
	return 0;
}

static inline void arch_irq_state_write(u64 state)
{
	(void)state;
}

static inline u64 arch_irq_mask_read(void)
{
	return 0;
}

static inline void arch_irq_mask_write(u64 mask)
{
	(void)mask;
}

static inline void arch_trap_vector_write(uintptr_t vector)
{
	(void)vector;
}

static inline u64 arch_fault_addr_read(void)
{
	return 0;
}

static inline void arch_wait_for_interrupt(void)
{
	asm volatile("idle 0");
}

static inline u64 arch_time_read(void)
{
	u64 val;
	asm volatile("rdtime.d %0, $r0" : "=r"(val));
	return val;
}

static inline void arch_shutdown(void)
{
	asm volatile("break 0");
}

static inline void arch_spin_hint(void)
{
	asm volatile("nop");
}

static inline void arch_mb(void)
{
	__asm__ __volatile__("dbar 0" ::: "memory");
}

static inline void arch_rmb(void)
{
	__asm__ __volatile__("dbar 0" ::: "memory");
}

static inline void arch_wmb(void)
{
	__asm__ __volatile__("dbar 0" ::: "memory");
}
