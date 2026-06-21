	.section .text
	.globl context_switch
context_switch:
	/* TODO: save and restore LoongArch callee-saved context. */
	break 0
	ret

	.globl context_switch_to
context_switch_to:
	/* TODO: restore an initial LoongArch context. */
	break 0
	ret
