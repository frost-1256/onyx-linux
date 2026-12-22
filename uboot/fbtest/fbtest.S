// SPDX-License-Identifier: GPL-2.0
// amazon-onyx bring-up probe: started by LK like an arm64 Image.
// Stops the watchdog, paints all three LK framebuffers red, then paints
// rows 600-679 by exception level (EL1 blue, EL2 green, EL3 white) and
// spins forever.
	.text
	.globl	_start
_start:
	b	entry			// code0
	.long	0			// code1
	.quad	0x80000			// text_offset
	.quad	0x1d10000		// image_size (as the LineageOS kernel)
	.quad	0xa			// flags: LE, 4K pages, anywhere
	.quad	0, 0, 0
	.ascii	"ARM\x64"
	.long	0

entry:
	// TOPRGU WDT_MODE: key 0x22 in bits 31:24, EN (bit 0) cleared
	ldr	x1, =0x10007000
	ldr	w2, =0x22000000
	str	w2, [x1]

	ldr	x1, =0xb7850000
	ldr	x2, =(800 * 1280 * 3)
	ldr	w3, =0xffff0000
1:	str	w3, [x1], #4
	subs	x2, x2, #1
	b.ne	1b

	mrs	x4, CurrentEL
	lsr	x4, x4, #2
	ldr	w3, =0xff0000ff		// EL1: blue
	cmp	x4, #2
	b.ne	2f
	ldr	w3, =0xff00ff00		// EL2: green
2:	cmp	x4, #3
	b.ne	3f
	ldr	w3, =0xffffffff		// EL3: white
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
6:	wfe
	b	6b
	.ltorg
