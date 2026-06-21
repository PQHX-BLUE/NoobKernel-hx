#pragma once

#include <hal/riscv.h>
#include <misc/stddef.h>

#define SATP_SV39 (8ULL << 60)
#define ARCH_MMU_ROOT_MAKE(pagetable) (SATP_SV39 | (((u64)(pagetable)) >> 12))

#define PA2PTE(pa) ((((u64)(pa)) >> PAGE_SHIFT) << 10)
#define PTE2PA(pte) (((pte) >> 10) << PAGE_SHIFT)

#define PTE_V (1L << 0)
#define PTE_R (1L << 1)
#define PTE_W (1L << 2)
#define PTE_X (1L << 3)
#define PTE_U (1L << 4)
#define PTE_G (1L << 5)
#define PTE_A (1L << 6)
#define PTE_D (1L << 7)
#define PTE_M (1L << 8)
#define PTE_FLAGS(pte) ((pte) & 0x3FF)
#define PTE_HW_FLAGS(pte) ((pte) & 0xFF)   /* hardware bits V/R/W/X/U/G/A/D */
#define PTE_RSW_MASK      0x300UL           /* bits 8-9: reserved for supervisor */

#define PXMASK 0x1FF
#define PXSHIFT(level) (PAGE_SHIFT + (9 * (level)))
#define PX(level, va) ((((u64)(va)) >> PXSHIFT(level)) & PXMASK)

typedef u64 pte_t;

static inline void arch_mmu_root_write(u64 root)
{
	w_satp(root);
}

static inline u64 arch_mmu_root_read(void)
{
	return r_satp();
}

static inline void arch_tlb_flush_all(void)
{
	sfence_vma();
}
