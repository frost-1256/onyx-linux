// SPDX-License-Identifier: GPL-2.0
/*
 * Draw the boot menu screens on the PC, as PPM files in the current directory:
 *   cc -DUI_HOST -Iuboot/board -idirafter <u-boot tree>/include \
 *      -o ui-preview uboot/ui-preview.c uboot/board/ui.c
 */
#include <stdio.h>
#include "ui.h"

static u32 fb[UI_W * UI_H];

static void save(const char *name)
{
	FILE *f = fopen(name, "wb");
	int i;

	if (!f)
		return;
	fprintf(f, "P6 %d %d 255\n", UI_W, UI_H);
	for (i = 0; i < UI_W * UI_H; i++) {
		fputc(fb[i] >> 16 & 0xff, f);
		fputc(fb[i] >> 8 & 0xff, f);
		fputc(fb[i] & 0xff, f);
	}
	fclose(f);
}

int main(void)
{
	const char *v = "2027.01-rc4  |  amazon-onyx";

	ui_boot(fb, v, "eMMC");
	ui_progress(fb, 13, 20);
	save("boot.ppm");
	ui_menu(fb, v, MENU_LINUX, NULL);
	save("menu.ppm");
	ui_menu(fb, v, MENU_LK, NULL);
	save("menu-lk.ppm");
	ui_menu(fb, v, MENU_SD, "Could not start from SD card");
	save("failed.ppm");
	ui_fastboot(fb, v);
	save("fastboot.ppm");
	return 0;
}
