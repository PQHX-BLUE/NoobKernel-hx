#pragma once

#if defined(QEMU) || defined(ARCH_riscv64)
#include <arch/riscv64/mmu.h>
#elif defined(ARCH_loongarch64)
#include <arch/loongarch64/mmu.h>
#else
#error "Unsupported ARCH for mmu.h"
#endif
