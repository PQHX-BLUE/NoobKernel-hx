#pragma once

#if defined(QEMU) || defined(ARCH_riscv64)
#include <arch/riscv64/trap.h>
#elif defined(ARCH_loongarch64)
#include <arch/loongarch64/trap.h>
#else
#error "Unsupported ARCH for trap.h"
#endif
