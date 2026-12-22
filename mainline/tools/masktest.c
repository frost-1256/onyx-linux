/*
 * Does the corner mask of the gamma block (0x34) change the picture? Paints the
 * top right and bottom left corners (noise, white, black) and reads the block's
 * own output checksum with the mask on and off, three frames each. The mask can
 * only show on pixels that are not black. Needs a still picture, and the lines
 * are visible while it runs; everything is put back at the end. Pin the
 * display's power domain first:
 *   echo on > /sys/devices/platform/soc/14003000.larb/power/control
 * Usage: masktest /dev/dri/cardN
 */
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define W 300
#define H 160
#define CFG (0x20 / 4)
#define SUM (0x2c / 4)
#define DBG (0x34 / 4)
#define LUT (0x700 / 4)

static volatile uint32_t *g;
static uint32_t *p, old[2 * H][W];
static struct drm_mode_fb_cmd2 fb;
static int fd;

static uint32_t *px(int corner, int y)
{
	return corner ? p + (fb.height - H + y) * (fb.pitches[0] / 4)
		      : p + y * (fb.pitches[0] / 4) + fb.width - W;
}

/* 0 noise, 1 white, 2 black: the checksum is a XOR, so equal pixels cancel out */
static void paint(int what)
{
	uint32_t n = 1;

	for (int k = 0; k < 2; k++)
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++)
				px(k, y)[x] = 0xff000000 | (what == 1 ? 0xffffff : what == 2 ? 0 :
					      (n = n * 1664525 + 1013904223) >> 8);
}

static uint32_t active_fb(void)
{
	uint32_t ids[32];
	struct drm_mode_get_plane_res r = { .plane_id_ptr = (uintptr_t)ids, .count_planes = 32 };

	if (ioctl(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &r))
		return 0;
	for (unsigned i = 0; i < r.count_planes; i++) {
		struct drm_mode_get_plane q = { .plane_id = ids[i] };

		if (!ioctl(fd, DRM_IOCTL_MODE_GETPLANE, &q) && q.fb_id)
			return q.fb_id;
	}
	return 0;
}

int main(int argc, char **argv)
{
	static const struct { const char *name; uint32_t mode, dbg; } st[] = {
		{ "bypass          ", 1, 0x80000006 }, { "gamma, mask on  ", 2, 0x80000006 },
		{ "gamma, mask off ", 2, 0 }, { "gamma, mask on  ", 2, 0x80000006 },
	};
	struct drm_set_client_cap cap = { .capability = DRM_CLIENT_CAP_UNIVERSAL_PLANES, .value = 1 };
	struct drm_mode_map_dumb m = { 0 };
	uint32_t cfg0, dbg0, lut0[512], id;
	int mem = open("/dev/mem", O_RDWR | O_SYNC);

	if (argc < 2 || mem < 0 || (fd = open(argv[1], O_RDWR | O_CLOEXEC)) < 0) { perror("open"); return 1; }
	ioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
	ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &cap);
	g = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, mem, 0x14012000);
	fb.fb_id = id = active_fb();
	if (g == MAP_FAILED || !id || ioctl(fd, DRM_IOCTL_MODE_GETFB2, &fb)) { puts("no picture"); return 1; }
	m.handle = fb.handles[0];
	if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &m)) { perror("map"); return 1; }
	p = mmap(0, (size_t)fb.pitches[0] * fb.height, PROT_READ | PROT_WRITE, MAP_SHARED, fd, m.offset);
	if (p == MAP_FAILED) { perror("mmap"); return 1; }
	for (int k = 0; k < 2; k++)
		for (int y = 0; y < H; y++)
			memcpy(old[k * H + y], px(k, y), W * 4);
	cfg0 = g[CFG]; dbg0 = g[DBG];
	printf("cfg %08x mask %08x size %08x\n", cfg0, dbg0, g[0x30 / 4]);
	for (int i = 0; i < 512; i++)
		lut0[i] = g[LUT + i];
	/* identity, as the driver writes it: even entries values, odd ones steps */
	if (!(cfg0 & 2))
		for (int i = 0; i < 512; i++) {
			uint32_t v = i & 1 ? 2 : i * 1023 / 511;

			g[LUT + i] = v << 20 | v << 10 | v;
		}
	for (int c = 0; c < 3; c++) {
		paint(c);
		for (unsigned s = 0; s < sizeof(st) / sizeof(st[0]); s++) {
			printf("corners %s  %s", c == 2 ? "black" : c ? "white" : "noise", st[s].name);
			g[DBG] = st[s].dbg;
			g[CFG] = (cfg0 & ~(3u | 7u << 28)) | st[s].mode | 1u << 28;
			for (int i = 0; i < 3; i++) {
				usleep(60000);
				printf("  %08x", g[SUM]);
			}
			puts(active_fb() == id ? "" : "  (picture changed)");
		}
	}
	g[CFG] = 1 | (cfg0 & ~3u);
	if (!(cfg0 & 2))
		for (int i = 0; i < 512; i++)
			g[LUT + i] = lut0[i];
	g[DBG] = dbg0;
	g[CFG] = cfg0;
	for (int k = 0; k < 2; k++)
		for (int y = 0; y < H; y++)
			memcpy(px(k, y), old[k * H + y], W * 4);
	printf("restored: cfg %08x mask %08x\n", g[CFG], g[DBG]);
	return 0;
}
