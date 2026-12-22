// SPDX-License-Identifier: GPL-2.0
/*
 * Read the JD9365D's registers back while it shows a picture and compare them
 * with what the panel driver wrote. Loading it does the work; it never stays
 * loaded. The picture flickers, and the display must be on.
 */
#include <drm/drm_mipi_dsi.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/of.h>

static const struct { u8 page, reg, val; } tab[] = {
#include "table.h"
};

#define TRIES 8

static int max = 1000;
module_param(max, int, 0);
static int gap = 50;
module_param(gap, int, 0);

static int __init paneldump_init(void)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, "amazon,onyx-jd9365d-tah-tg-boe");
	struct mipi_dsi_device *dsi = np ? of_find_mipi_dsi_device_by_node(np) : NULL;
	int page = -1, ok = 0, bad = 0, reads = 0, n = 0, t;
	u8 v = 0, got[TRIES], pm[12];
	int ret;

	of_node_put(np);
	if (!dsi)
		return -ENODEV;
	for (t = 0; t < 12; t++) {
		pm[t] = 0;
		ret = mipi_dsi_dcs_read(dsi, 0x0a, &pm[t], 1);
		msleep(gap);
	}
	pr_info("paneldump: power mode (0x0a) %*ph, vendor expects 1c\n", 12, pm);
	if (ret != 1)
		goto out;
	for (; n < ARRAY_SIZE(tab) && n < max; n++) {
		if (tab[n].page != page) {
			page = tab[n].page;
			mipi_dsi_dcs_write(dsi, 0xe0, &tab[n].page, 1);
		}
		/* About a quarter of the reads give 00 or rubbish: try again */
		for (t = 0; t < TRIES; t++) {
			got[t] = 0;
			ret = mipi_dsi_dcs_read(dsi, tab[n].reg, &got[t], 1);
			reads++;
			if (ret == 1 && got[t] == tab[n].val)
				break;
		}
		if (t < TRIES) {
			ok++;
		} else {
			bad++;
			pr_info("paneldump: %x:%02x wrote %02x reads %*ph\n", page, tab[n].reg, tab[n].val, TRIES, got);
		}
	}
	v = 0;
	mipi_dsi_dcs_write(dsi, 0xe0, &v, 1);
	pr_info("paneldump: %d registers, %d as written, %d never (%d reads)\n", n, ok, bad, reads);
out:
	/* Reading can leave the display off */
	mipi_dsi_dcs_set_display_on(dsi);
	put_device(&dsi->dev);
	return -ENODEV;
}
module_init(paneldump_init);
MODULE_DESCRIPTION("JD9365D register readback");
MODULE_LICENSE("GPL");
