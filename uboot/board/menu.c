// SPDX-License-Identifier: GPL-2.0
/*
 * amazon-onyx: boot screen and boot menu.
 *
 * "onyxmenu" shows the boot screen for BOOT_WAIT_MS and starts Linux. Pressing
 * a volume key meanwhile opens the menu. (Keys held at power-on never get
 * here: LK takes them for its recovery and fastboot modes.)
 */
#include <bcb.h>
#include <command.h>
#include <console.h>
#include <cpu_func.h>
#include <dm.h>
#include <env.h>
#include <malloc.h>
#include <stdio_dev.h>
#include <time.h>
#include <version.h>
#include <watchdog.h>
#include <asm/cache.h>
#include <asm/io.h>
#include <asm/system.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <power/pmic.h>
#include "ui.h"

#define ONYX_FB		0xb7850000UL	/* 800x1280 ARGB, left running by LK */
#define VERSION		PLAIN_VERSION "  |  amazon-onyx"

#define BOOT_WAIT_MS	2000
#define POLL_MS		10
#define REPEAT_DELAY_MS	500
#define REPEAT_MS	150

/* SoC keypad: a cleared bit is a pressed key */
#define KPD_MEM1	0x04
#define KPD_DEBOUNCE	0x18
#define KPD_SEL		0x20
#define KPD_EN		0x24

/* MT6357: a cleared bit is a pressed key */
#define MT6357_TOPSTATUS	0x24
#define TOPSTATUS_PWRKEY	BIT(1)
#define TOPSTATUS_HOMEKEY	BIT(3)

#define KEY_UP		BIT(0)
#define KEY_DOWN	BIT(1)
#define KEY_POWER	BIT(2)
#define KEY_VOLUME	(KEY_UP | KEY_DOWN)

static u32 *canvas;
static void __iomem *keypad;
static struct udevice *pmic;

/* The keypad node only needs its pins set up and its registers mapped. */
static int onyx_keypad_probe(struct udevice *dev)
{
	keypad = dev_read_addr_ptr(dev);
	if (!keypad)
		return -EINVAL;
	/* row 0, column 0, 32 ms; what the Linux driver sets */
	writel(0x400, keypad + KPD_DEBOUNCE);
	writel(BIT(10) | BIT(4), keypad + KPD_SEL);
	writel(1, keypad + KPD_EN);
	return 0;
}

static const struct udevice_id onyx_keypad_ids[] = {
	{ .compatible = "mediatek,mt8365-keypad" },
	{ }
};

U_BOOT_DRIVER(onyx_keypad) = {
	.name = "onyx_keypad",
	.id = UCLASS_NOP,
	.of_match = onyx_keypad_ids,
	.probe = onyx_keypad_probe,
};

static void keys_init(void)
{
	struct udevice *dev;

	if (!keypad &&
	    uclass_get_device_by_driver(UCLASS_NOP, DM_DRIVER_GET(onyx_keypad), &dev))
		printf("onyxmenu: no volume up key\n");
	if (!pmic &&
	    uclass_get_device_by_driver(UCLASS_PMIC, DM_DRIVER_GET(mtk_pwrap), &pmic))
		printf("onyxmenu: no volume down and power keys\n");
}

static int keys_down(void)
{
	int keys = 0, val;

	if (keypad && !(readl(keypad + KPD_MEM1) & 1))
		keys |= KEY_UP;
	val = pmic ? pmic_reg_read(pmic, MT6357_TOPSTATUS) : -ENODEV;
	if (val >= 0) {
		if (!(val & TOPSTATUS_HOMEKEY))
			keys |= KEY_DOWN;
		if (!(val & TOPSTATUS_PWRKEY))
			keys |= KEY_POWER;
	}
	return keys;
}

struct keys {
	int last;	/* previous sample */
	int stable;	/* debounced state */
	int changed;	/* bits that changed in the last keys_poll() */
	ulong repeat;	/* time of the next repeat */
};

static void keys_start(struct keys *k)
{
	/* keys that are already down do not count until they are released */
	k->last = keys_down();
	k->stable = k->last;
	k->changed = 0;
	k->repeat = 0;
}

/* one sample; returns the keys that were just pressed or that repeat */
static int keys_poll(struct keys *k)
{
	int now = keys_down(), pressed = 0;

	k->changed = 0;
	if (now == k->last && now != k->stable) {
		k->changed = now ^ k->stable;
		pressed = now & ~k->stable;
		k->stable = now;
		k->repeat = pressed & KEY_VOLUME ? get_timer(0) + REPEAT_DELAY_MS : 0;
	} else if (k->repeat && (k->stable & KEY_VOLUME) &&
		   time_after_eq(get_timer(0), k->repeat)) {
		pressed = k->stable & KEY_VOLUME;
		k->repeat = get_timer(0) + REPEAT_MS;
	}
	k->last = now;
	return pressed;
}

static void show(struct ui_rect r)
{
	u32 *fb = (u32 *)ONYX_FB;
	int x, y;

	for (y = r.y; y < r.y + r.h; y++)
		for (x = r.x; x < r.x + r.w; x++)
			fb[y * UI_W + x] = canvas[y * UI_W + x] | 0xff000000;
	flush_dcache_range(ONYX_FB + r.y * UI_W * 4,
			   ONYX_FB + (r.y + r.h) * UI_W * 4);
}

static void show_all(void)
{
	show((struct ui_rect){ 0, 0, UI_W, UI_H });
}

/* returns only if nothing could be started */
static void boot_entry(int entry)
{
	ui_boot(canvas, VERSION, entry == MENU_SD ? "microSD card" :
		entry == MENU_PREV ? "eMMC, previous kernel" : "eMMC");
	show_all();
	env_set("pxe_label_override", entry == MENU_PREV ? "onyx-prev" : NULL);
	run_command(entry == MENU_SD ? "run boot_sd" : "run boot_emmc", 0);
	env_set("pxe_label_override", NULL);
}

/*
 * While fastboot runs, the power key is a stdin device that sends Ctrl-C.
 */
static struct keys abort_keys;
static ulong abort_polled;
static bool abort_hit;

static int abort_tstc(struct stdio_dev *dev)
{
	/* fastboot asks all the time; do not slow down its transfers */
	if (!abort_hit && get_timer(abort_polled) >= 20) {
		abort_polled = get_timer(0);
		abort_hit = keys_poll(&abort_keys) & KEY_POWER;
	}
	return abort_hit;
}

static int abort_getc(struct stdio_dev *dev)
{
	abort_hit = false;
	return 0x03;
}

static bool run_fastboot(void)
{
	static bool registered;
	int ret;

	if (!registered) {
		struct stdio_dev dev = {
			.name = "onyxkeys",
			.flags = DEV_FLAGS_INPUT,
			.tstc = abort_tstc,
			.getc = abort_getc,
		};

		registered = !stdio_register(&dev);
	}
	ui_fastboot(canvas, VERSION);
	show_all();
	keys_start(&abort_keys);
	abort_hit = false;
	env_set("stdin", "serial,onyxkeys");
	ret = run_command("fastboot usb 0", 0);
	env_set("stdin", "serial");
	clear_ctrlc();
	return !ret;
}

/*
 * LK starts its own fastboot once when the misc partition says so. It clears
 * the command itself. Returns only if that could not be written.
 */
static void restart_to_lk_fastboot(void)
{
	if (!bcb_find_partition_and_load("mmc", 0, "misc") &&
	    !bcb_set(BCB_FIELD_COMMAND, "bootonce-bootloader") &&
	    !bcb_store())
		run_command("reset", 0);
}

static void menu(const char *note)
{
	struct keys keys;
	int sel = MENU_LINUX;

	for (;;) {
		int key;

		ui_menu(canvas, VERSION, sel, note);
		show_all();
		keys_start(&keys);
		for (;;) {
			key = keys_poll(&keys);
			if (key & KEY_VOLUME) {
				sel += key & KEY_UP ? MENU_COUNT - 1 : 1;
				sel %= MENU_COUNT;
				ui_menu(canvas, VERSION, sel, note);
				show_all();
			} else if (key & KEY_POWER) {
				break;
			}
			schedule();
			mdelay(POLL_MS);
		}

		note = NULL;
		switch (sel) {
		case MENU_FASTBOOT:
			if (!run_fastboot())
				note = "Fastboot could not start";
			break;
		case MENU_LK:
			restart_to_lk_fastboot();
			note = "LK fastboot could not start";
			break;
		case MENU_RESTART:
			run_command("reset", 0);
			break;
		case MENU_OFF:
			/* the TEE firmware cuts the power; black until then */
			memset(canvas, 0, UI_W * UI_H * 4);
			show_all();
			psci_system_off();
			break;
		default:
			boot_entry(sel);
			note = sel == MENU_SD ? "Could not start from SD card" :
			       "Could not start Linux";
			break;
		}
	}
}

/* returns true if a volume key was used */
static bool boot_wait(void)
{
	struct keys keys;
	ulong start = get_timer(0), t;

	ui_boot(canvas, VERSION, "eMMC");
	show_all();
	keys_start(&keys);
	while ((t = get_timer(start)) < BOOT_WAIT_MS) {
		show(ui_progress(canvas, BOOT_WAIT_MS - t, BOOT_WAIT_MS));
		keys_poll(&keys);
		/* a key held since before the screen counts when it is released */
		if (keys.changed & KEY_VOLUME)
			return true;
		schedule();
		mdelay(POLL_MS);
	}
	return false;
}

static int do_onyxmenu(struct cmd_tbl *cmdtp, int flag, int argc,
		       char *const argv[])
{
	/* the screen belongs to the menu; messages go to the UART */
	env_set("stdout", "serial");
	env_set("stderr", "serial");
	if (!canvas)
		canvas = malloc(UI_W * UI_H * 4);
	if (!canvas)
		return CMD_RET_FAILURE;
	keys_init();

	if (argc > 1) {
		if (!strcmp(argv[1], "lk")) {
			restart_to_lk_fastboot();
			return CMD_RET_FAILURE;
		}
		if (strcmp(argv[1], "fastboot"))
			return CMD_RET_USAGE;
		run_fastboot();
		menu(NULL);
	}
	if (boot_wait())
		menu(NULL);
	boot_entry(MENU_LINUX);
	return CMD_RET_FAILURE;
}

U_BOOT_CMD(onyxmenu, 2, 0, do_onyxmenu, "boot screen and boot menu",
	   "- start Linux, or open the menu when a volume key is pressed\n"
	   "onyxmenu fastboot - start fastboot, then the menu\n"
	   "onyxmenu lk - restart into LK's fastboot");
