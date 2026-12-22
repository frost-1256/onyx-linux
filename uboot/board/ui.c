// SPDX-License-Identifier: GPL-2.0
/*
 * amazon-onyx: the boot menu screens.
 *
 * The look (colours, font, cards, pills, bars) is a C port of the drawing code
 * of the Silica boot menu (https://github.com/frost-1256/silica,
 * crates/boot-uefi/src/menu.rs). It only draws into a UI_W x UI_H xRGB8888
 * buffer, so ui-preview.c can run it on the PC.
 */
#include "ui.h"
#ifdef UI_HOST
#include <stdio.h>
#include <string.h>
#else
#include <stdio.h>
#include <linux/string.h>
#endif
#include <video_font_8x16.h>
#include <video_font_sun12x22.h>
#include "font8x8.h"

#define COL_BG_TOP	0x0a0e1a
#define COL_BG_BOT	0x131c31
#define COL_HEADER	0x0f172a
#define COL_DIVIDER	0x1e293b
#define COL_CARD	0x162036
#define COL_CARD_BORDER	0x263652
#define COL_CARD_SEL	0x1c2e4a
#define COL_ACCENT	0x38bdf8	/* sky cyan */
#define COL_ACCENT_DIM	0x0ea5e9	/* deep cyan */
#define COL_TEXT	0xf8fafc
#define COL_MUTED	0x94a3b8
#define COL_BADGE_BG	0x1e293b
#define COL_BADGE_ON	0x10b981	/* emerald */
#define COL_BADGE_WARN	0xf59e0b	/* amber */
#define COL_TRACK	0x1e293b
#define COL_WATER	0x2a86b4
#define COL_BOAT	0xfbbf24

#define HEADER_H	84
#define FOOTER_H	46
#define CARD_W		(UI_W - 120)
#define CARD_X		60

static void fill(u32 *fb, int x, int y, int w, int h, u32 col)
{
	int x1 = x + w, y1 = y + h, i;

	if (x < 0)
		x = 0;
	if (y < 0)
		y = 0;
	if (x1 > UI_W)
		x1 = UI_W;
	if (y1 > UI_H)
		y1 = UI_H;
	for (; y < y1; y++)
		for (i = x; i < x1; i++)
			fb[y * UI_W + i] = col;
}

static int mix(u32 a, u32 b, int shift, int t, int span)
{
	int ca = (a >> shift) & 0xff, cb = (b >> shift) & 0xff;

	return (ca + (cb - ca) * t / span) << shift;
}

static void backdrop(u32 *fb, int x, int y, int w, int h)
{
	for (h += y; y < h; y++)
		fill(fb, x, y, w, 1,
		     mix(COL_BG_TOP, COL_BG_BOT, 16, y, UI_H) |
		     mix(COL_BG_TOP, COL_BG_BOT, 8, y, UI_H) |
		     mix(COL_BG_TOP, COL_BG_BOT, 0, y, UI_H));
}

/* a card with 4 px chamfered corners */
static void card(u32 *fb, int x, int y, int w, int h, u32 bg, u32 border, int bw)
{
	static const u8 corner[4][2] = { { 2, 1 }, { 3, 1 }, { 1, 2 }, { 1, 3 } };
	int i;

	fill(fb, x + 4, y, w - 8, h, bg);
	fill(fb, x + 2, y + 1, w - 4, h - 2, bg);
	fill(fb, x + 1, y + 2, w - 2, h - 4, bg);
	fill(fb, x, y + 4, w, h - 8, bg);

	fill(fb, x + 4, y, w - 8, bw, border);
	fill(fb, x + 4, y + h - bw, w - 8, bw, border);
	fill(fb, x, y + 4, bw, h - 8, border);
	fill(fb, x + w - bw, y + 4, bw, h - 8, border);

	for (i = 0; i < 4; i++) {
		int cx = corner[i][0], cy = corner[i][1];

		fill(fb, x + cx, y + cy, bw, bw, border);
		fill(fb, x + w - 1 - cx, y + cy, bw, bw, border);
		fill(fb, x + cx, y + h - 1 - cy, bw, bw, border);
		fill(fb, x + w - 1 - cx, y + h - 1 - cy, bw, bw, border);
	}
}

static void diamond(u32 *fb, int cx, int cy, int r, u32 top, u32 bottom)
{
	int dy;

	for (dy = -r; dy <= r; dy++) {
		int span = r - (dy < 0 ? -dy : dy);

		fill(fb, cx - span, cy + dy, span * 2 + 1, 1, dy < 0 ? top : bottom);
	}
}

static void glyph(u32 *fb, int x, int y, const u8 *bits, u32 col, int scale)
{
	int gx, gy;

	for (gy = 0; gy < 8; gy++)
		for (gx = 0; gx < 8; gx++)
			if (bits[gy] & (0x80 >> gx))
				fill(fb, x + gx * scale, y + gy * scale,
				     scale, scale, col);
}

/* returns the x position after the text */
static int text(u32 *fb, int x, int y, const char *s, u32 col, int scale)
{
	for (; *s; s++, x += 8 * scale)
		glyph(fb, x, y, font8x8[*s >= 0x20 && *s <= 0x7e ? *s - 0x20 : 0],
		      col, scale);
	return x;
}

static int pill_w(const char *s)
{
	return strlen(s) * 8 + 24;
}

/* a pill whose right edge is at x1 */
static void pill(u32 *fb, int x1, int y, const char *s, u32 bg, u32 fg)
{
	int w = pill_w(s);

	card(fb, x1 - w, y, w, 22, bg, bg, 1);
	text(fb, x1 - w + 12, y + 7, s, fg, 1);
}

/*
 * The submarine of U-Boot's ufetch command (cmd/ufetch.c), \1 = water,
 * \2 = boat, \3 = its shadow.
 */
static const char * const submarine[] = {
	"\1                  ......::......                   ",
	"\1             ...::::::::::::::::::...              ",
	"\1          ..::::::::::::::::::::::::::..           ",
	"\1        .::::.:::::::::::::::...::::.::::.         ",
	"\1      .::::::::::::::::::::..::::::::::::::.       ",
	"\1    .::.:::::::::::::::::::\2=*%#*\1::::::::::.::.     ",
	"\1   .:::::::::::::::::.....\2*%%*-\1:....::::::::::.    ",
	"\1  .:.:::...:::::::::.:-\2===##*---==-\1::::::::::.:.   ",
	"\1 .::::..::::........\2-***#****###****-\1...::::::.:.  ",
	"\1 ::.:.-\2+***+=\1::-\2=+**#%%%%%%%%%%%%###*= \1-::...::::. ",
	"\1.:.::-\2*****###%%%%%%%%%%%%%%%%%%%%%%%%%%#*=\1:..:::: ",
	"\1.::\2##\1:\2***#%%%%%%#####%%%%%%%####%%%%%####%%%*\1-.::. ",
	"\1:.:\2#%\1::\2*%%%%%%%#*****##%%%#*****##%%##*****#%%+\1.::.",
	"\1.::\2**==#%%%%%%%##****#%%%%##****#%%%%#****###%%\1:.. ",
	"\1..:\2#%\1::\2*%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%#%%%%%+ \1.:.",
	"\1 ::\2##\1:\2+**#%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%* \1-.:: ",
	"\1 ..::-\2#****#%#%%%%%%%%%%%%%%%%%%%%%%%%%%#*=\1-..::.  ",
	"\1  ...:=\2*****=\1::-\3=+**###%%%%%%%%###**+=  \1--:...:::  ",
	"\1   .::.::--:........::::::--::::::......::::::.    ",
	"\1    .::.....::::::::::...........:::::::::.::.     ",
	"\1      .::::::::::::::::::::::::::::::::::::.       ",
	"\1        .::::.::::::::::::::::::::::.::::.         ",
	"\1          ..::::::::::::::::::::::::::..           ",
	"\1             ...::::::::::::::::::...              ",
	"\1                  ......::......                   ",
};

#define ART_COLS	51
#define ART_ROWS	25

/* font: w x h pixels, w / 8 bytes (rounded up) per line, 256 characters */
static void draw_submarine(u32 *fb, int y, const u8 *font, int w, int h)
{
	static const u32 cols[] = { 0, COL_WATER, COL_BOAT, COL_MUTED };
	int row, gx, gy, bytes = (w + 7) / 8;

	for (row = 0; row < ART_ROWS; row++, y += h) {
		const char *s = submarine[row];
		int x = (UI_W - ART_COLS * w) / 2;
		u32 col = COL_WATER;

		for (; *s; s++) {
			const u8 *g = font + *s * h * bytes;

			if (*s < 4) {
				col = cols[(int)*s];
				continue;
			}
			for (gy = 0; gy < h; gy++)
				for (gx = 0; gx < w; gx++)
					if (g[gy * bytes + gx / 8] & (0x80 >> gx % 8))
						fill(fb, x + gx, y + gy, 1, 1, col);
			x += w;
		}
	}
}

/* 612 x 550 pixels */
static void submarine_big(u32 *fb)
{
	draw_submarine(fb, 106, video_fontdata_12x22, 12, 22);
}

/* 408 x 400 pixels */
static void submarine_small(u32 *fb)
{
	draw_submarine(fb, 98, video_fontdata_8x16, 8, 16);
}

static void chrome(u32 *fb, const char *version, const char *footer)
{
	backdrop(fb, 0, 0, UI_W, UI_H);
	fill(fb, 0, 0, UI_W, HEADER_H, COL_HEADER);
	fill(fb, 0, HEADER_H, UI_W, 2, COL_DIVIDER);
	diamond(fb, 48, HEADER_H / 2, 18, COL_ACCENT, COL_ACCENT_DIM);
	diamond(fb, 48, HEADER_H / 2, 9, COL_TEXT, COL_TEXT);
	text(fb, 82, 20, "U-BOOT", COL_TEXT, 3);
	text(fb, 84, 50, version, COL_MUTED, 1);
	pill(fb, UI_W - 32, 31, "MT8168 ARM64", COL_BADGE_BG, COL_ACCENT);

	fill(fb, 0, UI_H - FOOTER_H, UI_W, FOOTER_H, COL_HEADER);
	fill(fb, 0, UI_H - FOOTER_H, UI_W, 1, COL_DIVIDER);
	text(fb, 36, UI_H - FOOTER_H + 15, footer, COL_MUTED, 2);
}

struct ui_rect ui_progress(u32 *fb, int left, int total)
{
	int y = 990, x;

	backdrop(fb, CARD_X, y, CARD_W, 60);
	x = text(fb, CARD_X, y, "Starting Linux", COL_TEXT, 3);
	fill(fb, x + 12, y - 4, 16, 30, COL_ACCENT);
	fill(fb, CARD_X, y + 46, CARD_W, 8, COL_TRACK);
	fill(fb, CARD_X, y + 46, CARD_W * (total - left) / total, 8, COL_ACCENT);
	return (struct ui_rect){ CARD_X, y - 4, CARD_W, 64 };
}

void ui_boot(u32 *fb, const char *version, const char *from)
{
	const char *info[][2] = {
		{ "device", "Fire HD 8 (2020)" },
		{ "soc", "MediaTek MT8168" },
		{ "memory", "2 GiB" },
		{ "boot", from },
	};
	int i;

	chrome(fb, version, "Vol Up/Down: Boot Menu");
	submarine_big(fb);
	card(fb, CARD_X, 700, CARD_W, 232, COL_CARD, COL_CARD_BORDER, 1);
	for (i = 0; i < 4; i++) {
		int y = 700 + 28 + i * 52;

		text(fb, CARD_X + 28, y, info[i][0], COL_MUTED, 2);
		text(fb, CARD_X + 200, y, info[i][1], COL_TEXT, 2);
		if (i)
			fill(fb, CARD_X + 28, y - 18, CARD_W - 56, 1, COL_CARD_BORDER);
	}
	ui_progress(fb, 1, 1);
}

#define MENU_CARD_H	78

void ui_menu(u32 *fb, const char *version, int sel, const char *note)
{
	static const struct {
		const char *title, *desc, *tag;
	} items[MENU_COUNT] = {
		[MENU_LINUX] = { "Start Linux", "Default kernel on eMMC", "EMMC" },
		[MENU_PREV] = { "Previous kernel", "Kernel before the last update", "FALLBACK" },
		[MENU_SD] = { "Boot from SD card", "System on the microSD card", "SD" },
		[MENU_FASTBOOT] = { "U-Boot fastboot", "SD card and kernel tests over USB", "USB" },
		[MENU_LK] = { "LK fastboot", "Restart to flash the eMMC over USB", "LK" },
		[MENU_RESTART] = { "Restart", "Reset the tablet", "RESET" },
		[MENU_OFF] = { "Power off", "Turn the tablet off", "OFF" },
	};
	int i;

	chrome(fb, version, "Vol Up/Down: Move   Power: Select");
	submarine_small(fb);
	text(fb, CARD_X, 520, note ? note : "BOOT MENU",
	     note ? COL_BADGE_WARN : COL_ACCENT, 2);
	for (i = 0; i < MENU_COUNT; i++) {
		int y = 554 + i * (MENU_CARD_H + 14);
		bool on = i == sel;

		card(fb, CARD_X, y, CARD_W, MENU_CARD_H, on ? COL_CARD_SEL : COL_CARD,
		     on ? COL_ACCENT : COL_CARD_BORDER, on ? 2 : 1);
		if (on)
			fill(fb, CARD_X + 2, y + 10, 6, MENU_CARD_H - 20, COL_ACCENT);
		text(fb, CARD_X + 28, y + 13, items[i].title, COL_TEXT, 3);
		text(fb, CARD_X + 28, y + 48, items[i].desc, COL_MUTED, 2);
		pill(fb, CARD_X + CARD_W - 24, y + (MENU_CARD_H - 22) / 2, items[i].tag,
		     on ? COL_ACCENT_DIM : COL_BADGE_BG, on ? COL_TEXT : COL_MUTED);
	}
}

void ui_fastboot(u32 *fb, const char *version)
{
	chrome(fb, version, "Power: Boot Menu");
	submarine_big(fb);
	text(fb, CARD_X, 700, "FASTBOOT", COL_ACCENT, 2);
	card(fb, CARD_X, 734, CARD_W, 92, COL_CARD_SEL, COL_ACCENT, 2);
	fill(fb, CARD_X + 2, 744, 6, 72, COL_ACCENT);
	text(fb, CARD_X + 28, 752, "Ready", COL_TEXT, 3);
	text(fb, CARD_X + 28, 790, "Connect the USB cable to a PC", COL_MUTED, 2);
	pill(fb, CARD_X + CARD_W - 24, 769, "USB", COL_ACCENT_DIM, COL_TEXT);
}
