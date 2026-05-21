.section .text
.globl kernelvec
.align 4

kernelvec:
	csrr t0, sepc
	csrr t1, sstatus
	csrr t2, scause

	sd t0, 0(gp)
	sd t1, 8(gp)
	sd t2, 16(gp)

	sd ra, 24(gp)
	sd sp, 32(gp)
	sd gp, 40(gp)
	sd tp, 48(gp)
	sd t0, 56(gp)
	sd t1, 64(gp)
	sd t2, 72(gp)
	sd s0, 80(gp)
	sd s1, 88(gp)
	sd a0, 96(gp)
	sd a1, 104(gp)
	sd a2, 112(gp)
	sd a3, 120(gp)
	sd a4, 128(gp)
	sd a5, 136(gp)
	sd a6, 144(gp)
	sd a7, 152(gp)
	sd s2, 160(gp)
	sd s3, 168(gp)
	sd s4, 176(gp)
	sd s5, 184(gp)
	sd s6, 192(gp)
	sd s7, 200(gp)
	sd s8, 208(gp)
	sd s9, 216(gp)
	sd s10, 224(gp)
	sd s11, 232(gp)
	sd t3, 240(gp)
	sd t4, 248(gp)
	sd t5, 256(gp)
	sd t6, 264(gp)

	mv a0, gp
	call kerneltrap

.globl kernelret
kernelret:
	ld ra, 24(gp)
	ld sp, 32(gp)
	ld gp, 40(gp)
	ld tp, 48(gp)
	ld t0, 56(gp)
	ld t1, 64(gp)
	ld t2, 72(gp)
	ld s0, 80(gp)
	ld s1, 88(gp)
	ld a0, 96(gp)
	ld a1, 104(gp)
	ld a2, 112(gp)
	ld a3, 120(gp)
	ld a4, 128(gp)
	ld a5, 136(gp)
	ld a6, 144(gp)
	ld a7, 152(gp)
	ld s2, 160(gp)
	ld s3, 168(gp)
	ld s4, 176(gp)
	ld s5, 184(gp)
	ld s6, 192(gp)
	ld s7, 200(gp)
	ld s8, 208(gp)
	ld s9, 216(gp)
	ld s10, 224(gp)
	ld s11, 232(gp)
	ld t3, 240(gp)
	ld t4, 248(gp)
	ld t5, 256(gp)
	ld t6, 264(gp)

	ld t0, 0(gp)
	ld t1, 8(gp)
	csrw sepc, t0
	csrw sstatus, t1

	sret
