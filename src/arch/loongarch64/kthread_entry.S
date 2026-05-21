	.section .text
	.globl kthread_start
	.align 4
kthread_start:
	/* TODO: load fn/arg according to the LoongArch kernel stack layout. */
	break 0
	bl kthread_exit
