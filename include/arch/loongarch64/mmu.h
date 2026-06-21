#pragma once

#include <misc/stddef.h>

#define PTE_V (1ULL << 0)
#define PTE_R (1ULL << 1)
#define PTE_W (1ULL << 2)
#define PTE_X (1ULL << 3)
#define PTE_U (1ULL << 4)
#define PTE_G (1ULL << 5)
#define PTE_A (1ULL << 6)
#define PTE_D (1ULL << 7)
#define PTE_M (1ULL << 8)

#define PTE_FLAGS(pte) ((pte) & 0x3FF)
#define PTE_HW_FLAGS(pte) ((pte) & 0xFF)   /* hardware bits V/R/W/X/U/G/A/D */
#define PTE_RSW_MASK      0x300UL           /* bits 8-9: reserved for supervisor */
#define PA2PTE(pa) ((((u64)(pa)) >> PAGE_SHIFT) << 12)
#define PTE2PA(pte) (((pte) >> 12) << PAGE_SHIFT)

#define PXMASK 0x1FF
#define PXSHIFT(level) (PAGE_SHIFT + (9 * (level)))
#define PX(level, va) ((((u64)(va)) >> PXSHIFT(level)) & PXMASK)

#define ARCH_MMU_ROOT_MAKE(pagetable) ((u64)(pagetable))

typedef u64 pte_t;

void arch_mmu_root_write(u64 root);
u64 arch_mmu_root_read(void);
void arch_tlb_flush_all(void);
