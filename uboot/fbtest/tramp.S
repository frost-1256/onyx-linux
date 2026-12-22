// Trampoline appended to a LineageOS-sized Image: copy the payload that
// follows (length in the quad just before it) to 0x40080000 and jump there,
// keeping x0 (LK's DTB pointer) intact.
	.text
	.globl	tramp
tramp:
	adr	x1, psize
	ldr	x3, [x1], #8
	ldr	x2, =0x40080000
	mov	x4, x2
1:	ldr	x5, [x1], #8
	str	x5, [x2], #8
	subs	x3, x3, #8
	b.gt	1b
	dsb	sy
	ic	iallu
	dsb	sy
	isb
	br	x4
	.ltorg
	.balign	8
psize:	.quad	0
