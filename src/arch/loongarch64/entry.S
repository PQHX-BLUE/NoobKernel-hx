#define __ASSEMBLY__
#include <config.h>

	.section .text.entry
	.globl _entry
_entry:
	/* LoongArch boot ABI support is still being wired up. */
	break 0

	.section .bss.stack
	.globl boot_stack
boot_stack:
	.space BOOT_STACK_SIZE * CPU_NUM
	.globl boot_stack_top
boot_stack_top:
