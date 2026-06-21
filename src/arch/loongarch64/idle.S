	.section .text
	.globl idle_loop
idle_loop:
	idle 0
	b idle_loop
