	.section .text
	.globl kernelvec
	.align 4
kernelvec:
	/* TODO: save LoongArch registers into struct ktrapframe. */
	break 0

	.globl kernelret
kernelret:
	/* TODO: restore LoongArch registers and return from exception. */
	ertn

	.section trampsec
	.globl trampoline
trampoline:
	.align 4

	.globl uservec
uservec:
	break 0

	.globl userret
userret:
	break 0
