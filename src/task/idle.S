.globl idle_loop
idle_loop:
	nop
	call sched_yield
	j idle_loop