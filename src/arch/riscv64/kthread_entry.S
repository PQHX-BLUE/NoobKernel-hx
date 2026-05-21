.section .text
.globl kthread_start
.align 4
kthread_start:
	ld t0, 0(sp)
	ld a0, 8(sp)
	addi sp, sp, 16
	jalr t0

	call kthread_exit
