#include <arch/mmu.h>

static u64 loongarch64_mmu_root;

void arch_mmu_root_write(u64 root)
{
	loongarch64_mmu_root = root;
}

u64 arch_mmu_root_read(void)
{
	return loongarch64_mmu_root;
}

void arch_tlb_flush_all(void)
{
	/* TODO: issue LoongArch TLB invalidation once MMU setup is implemented. */
}
