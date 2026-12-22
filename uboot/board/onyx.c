// SPDX-License-Identifier: GPL-2.0
/*
 * amazon-onyx: take over the framebuffers LK left running.
 *
 * LK set up three 800x1280 ARGB buffers. The first is the bottom layer (the
 * console); the second is alpha-blended on top of it and holds LK's mode text
 * ("=> RECOVERY mode..."), which would stay over everything drawn later.
 */
#include <cpu_func.h>
#include <init.h>
#include <linux/string.h>
#include <linux/types.h>

#define ONYX_FB		0xb7850000UL
#define ONYX_FB_SIZE	(3 * 800 * 1280 * 4)

int board_early_init_r(void)
{
	/* 0x00000000 is transparent black */
	memset((void *)ONYX_FB, 0, ONYX_FB_SIZE);
	flush_dcache_range(ONYX_FB, ONYX_FB + ONYX_FB_SIZE);
	return 0;
}
