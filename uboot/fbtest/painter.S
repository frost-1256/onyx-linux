// Position-independent painter: paint all three LK framebuffers red, rows
// 600-679 by exception level (EL1 blue, EL2 green, EL3 white), then stop the
// watchdog and spin.
	.text
	.globl	painter
painter:
	ldr	x1, =0xb7850000
	ldr	x2, =(800 * 1280 * 3)
	ldr	w3, =0xffff0000
1:	str	w3, [x1], #4
	subs	x2, x2, #1
	b.ne	1b
	mrs	x4, CurrentEL
	lsr	x4, x4, #2
	ldr	w3, =0xff0000ff
	cmp	x4, #2
	b.ne	2f
	ldr	w3, =0xff00ff00
2:	cmp	x4, #3
	b.ne	3f
	ldr	w3, =0xffffffff
3:	ldr	x5, =0xb7850000
	mov	x6, #3
4:	ldr	x1, =(600 * 800 * 4)
	add	x1, x1, x5
	ldr	x2, =(80 * 800)
5:	str	w3, [x1], #4
	subs	x2, x2, #1
	b.ne	5b
	ldr	x7, =(800 * 1280 * 4)
	add	x5, x5, x7
	subs	x6, x6, #1
	b.ne	4b
	dsb	sy
	ldr	x1, =0x10007000
	ldr	w2, =0x22000000
	str	w2, [x1]
6:	wfe
	b	6b
	.ltorg
