/* SPDX-License-Identifier: GPL-2.0 */
/* amazon-onyx: keep the DTB pointer the stock LK passes in x0. */
#include <linux/linkage.h>

ENTRY(save_boot_params)
	adr	x9, onyx_lk_fdt
	str	x0, [x9]
	b	save_boot_params_ret
ENDPROC(save_boot_params)

	.data
	.balign	8
	.globl	onyx_lk_fdt
onyx_lk_fdt:
	.quad	0
