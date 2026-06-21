#pragma once

#if defined(QEMU) || defined(ARCH_riscv64)
#include <arch/riscv64/cpu.h>
#elif defined(ARCH_loongarch64)
#include <arch/loongarch64/cpu.h>
#else
#error "Unsupported ARCH for cpu.h"
#endif
