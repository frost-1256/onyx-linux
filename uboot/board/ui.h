/* SPDX-License-Identifier: GPL-2.0 */
/* amazon-onyx: boot screens (see ui.c) */
#ifndef __ONYX_UI_H
#define __ONYX_UI_H

#ifdef UI_HOST
#include <stdbool.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint32_t u32;
#define __maybe_unused __attribute__((unused))
#else
#include <linux/types.h>
#endif

#define UI_W	800
#define UI_H	1280

enum {
	MENU_LINUX, MENU_PREV, MENU_SD, MENU_FASTBOOT, MENU_LK, MENU_RESTART,
	MENU_OFF, MENU_COUNT
};

struct ui_rect { int x, y, w, h; };

/* from: where the system is started from */
void ui_boot(u32 *fb, const char *version, const char *from);
/* the bar of the boot screen; returns the changed area */
struct ui_rect ui_progress(u32 *fb, int left, int total);
/* note: a message in place of the title, or NULL */
void ui_menu(u32 *fb, const char *version, int sel, const char *note);
void ui_fastboot(u32 *fb, const char *version);

#endif
