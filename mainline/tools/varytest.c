/*
 * Paint the corners white with the CPU, as cornertest does, and drive the
 * panel a bit differently every few seconds, with the number of the variant in
 * the middle of the screen, so that one look tells which of them help.
 *   1, 7 as it is          2, 3 longer lines (+8 %, +33 %)
 *   4 clock lane always on 5 backlight dimmed    6 bias 5.6 V instead of 6.0 V
 * Every change is undone at the end. Pin the display's power domain first:
 *   echo on > /sys/devices/platform/soc/14003000.larb/power/control
 * Usage: varytest /dev/dri/cardN <seconds> <seconds per variant>
 */
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/i2c-dev.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define W 300
#define H 160
#define MAXB 8
#define DW 240			/* the box with the number */
#define DH 400
#define NVAR 7

static struct { uint64_t ino; uint32_t pitch, w, h; uint32_t *p; uint32_t *old; } buf[MAXB];
static int fd, nbuf;
static volatile sig_atomic_t stop;

static void quit(int s) { (void)s; stop = 1; }

static uint32_t *px(int b, int corner, int y)
{
	return corner ? buf[b].p + (buf[b].h - H + y) * (buf[b].pitch / 4)
		      : buf[b].p + y * (buf[b].pitch / 4) + buf[b].w - W;
}

static uint32_t *box(int b, int y);

static uint32_t active_fb(void)
{
	uint32_t ids[32];
	struct drm_mode_get_plane_res r = { .plane_id_ptr = (uintptr_t)ids, .count_planes = 32 };

	if (ioctl(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &r))
		return 0;
	for (unsigned i = 0; i < r.count_planes; i++) {
		struct drm_mode_get_plane p = { .plane_id = ids[i] };

		if (!ioctl(fd, DRM_IOCTL_MODE_GETPLANE, &p) && p.fb_id)
			return p.fb_id;
	}
	return 0;
}

static int find(uint32_t id)
{
	struct drm_mode_fb_cmd2 f = { .fb_id = id };
	struct drm_mode_map_dumb m = { 0 };
	struct drm_prime_handle ph = { .flags = DRM_CLOEXEC };
	struct drm_gem_close c = { 0 };
	struct stat st = { 0 };
	int n = -1;

	if (!id || ioctl(fd, DRM_IOCTL_MODE_GETFB2, &f) || !f.handles[0])
		return -1;
	ph.handle = c.handle = f.handles[0];
	if (ioctl(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &ph))
		goto out;
	fstat(ph.fd, &st);
	close(ph.fd);
	for (n = 0; n < nbuf; n++)
		if (buf[n].ino == st.st_ino)
			goto out;
	m.handle = f.handles[0];
	n = -1;
	if (nbuf == MAXB || f.width < W || f.height < 2 * H || ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &m))
		goto out;
	buf[nbuf].p = mmap(0, (size_t)f.pitches[0] * f.height, PROT_READ | PROT_WRITE, MAP_SHARED, fd, m.offset);
	if (buf[nbuf].p == MAP_FAILED)
		goto out;
	n = nbuf++;
	buf[n].ino = st.st_ino; buf[n].pitch = f.pitches[0]; buf[n].w = f.width; buf[n].h = f.height;
	buf[n].old = malloc((2 * W * H + DW * DH) * 4);
	for (int y = 0; y < DH; y++)
		memcpy(buf[n].old + 2 * W * H + y * DW, box(n, y), DW * 4);
	for (int k = 0; k < 2; k++)
		for (int y = 0; y < H; y++)
			memcpy(buf[n].old + (k * H + y) * W, px(n, k, y), W * 4);
	printf("buffer %d: %ux%u\n", n, f.width, f.height);
out:
	ioctl(fd, DRM_IOCTL_GEM_CLOSE, &c);
	return n;
}

static uint32_t *box(int b, int y)
{
	return buf[b].p + (buf[b].h / 2 - DH / 2 + y) * (buf[b].pitch / 4) + buf[b].w / 2 - DW / 2;
}

/* Seven segments: bits 0-6 = top, top right, bottom right, bottom, bottom left, top left, middle */
static uint32_t digit(int n, int x, int y)
{
	static const uint8_t seg[] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };
	int t = 36, m = 20, l = x < m + t, r = x >= DW - m - t, up = y < DH / 2, on = 0;

	if (x < m || x >= DW - m || y < m || y >= DH - m)
		return 0;
	on |= (seg[n] & 1) && y < m + t;
	on |= (seg[n] & 2) && r && up;
	on |= (seg[n] & 4) && r && !up;
	on |= (seg[n] & 8) && y >= DH - m - t;
	on |= (seg[n] & 16) && l && !up;
	on |= (seg[n] & 32) && l && up;
	on |= (seg[n] & 64) && y >= DH / 2 - t / 2 && y < DH / 2 + t / 2;
	return on ? 0xffffffff : 0;
}

static volatile uint32_t *dsi;
static char bl[128], dpms[128];
static int i2c = -1;
static uint32_t hfp0, ckl0, txrx0;
static int bl0;

static int on(void)
{
	char v[8] = "";
	int f = open(dpms, O_RDONLY);

	if (f >= 0) { if (read(f, v, 7) < 0) v[0] = 0; close(f); }
	return !strncmp(v, "On", 2);
}

static void bright(int v)
{
	FILE *f = fopen(bl, "w");

	if (f) { fprintf(f, "%d\n", v); fclose(f); }
}

static void bias(uint8_t v)
{
	uint8_t p[2] = { 0xb3, v }, n[2] = { 0xb4, v };

	if (write(i2c, p, 2) != 2 || write(i2c, n, 2) != 2)
		perror("bias");
}

/* The driver writes its own timing at every unblank, so check all the time */
static void regs(int var)
{
	uint32_t add = var == 2 ? 240 : var == 3 ? 960 : 0;
	uint32_t tx = var == 4 ? txrx0 & ~(1u << 16) : txrx0;

	if (dsi[0x58 / 4] != hfp0 + add) { dsi[0x64 / 4] = ckl0 + add; dsi[0x58 / 4] = hfp0 + add; }
	if (dsi[0x18 / 4] != tx) dsi[0x18 / 4] = tx;
}

static void variant(int from, int to)
{
	if (from == 5) bright(bl0);
	if (to == 5) bright(300);
	if (from == 6) bias(0x68);
	if (to == 6) bias(0x60);
}

int main(int argc, char **argv)
{
	struct drm_set_client_cap cap = { .capability = DRM_CLIENT_CAP_UNIVERSAL_PLANES, .value = 1 };
	time_t start = time(0), end = start + (argc > 2 ? atoi(argv[2]) : 10);
	int per = argc > 3 ? atoi(argv[3]) : 8, var = 0, mem = open("/dev/mem", O_RDWR | O_SYNC);
	uint32_t white[W], row[DH][DW];
	glob_t g;
	FILE *f;

	if (argc < 2 || (fd = open(argv[1], O_RDWR | O_CLOEXEC)) < 0) { perror("open"); return 1; }
	ioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
	ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &cap);
	signal(SIGTERM, quit); signal(SIGINT, quit); signal(SIGHUP, SIG_IGN);
	if (glob("/sys/class/backlight/*/brightness", 0, 0, &g)) return 1;
	strncpy(bl, g.gl_pathv[0], sizeof(bl) - 1);
	if (glob("/sys/class/drm/card*-DSI-1/dpms", 0, 0, &g)) return 1;
	strncpy(dpms, g.gl_pathv[0], sizeof(dpms) - 1);
	if (!(f = fopen(bl, "r")) || fscanf(f, "%d", &bl0) != 1) return 1;
	fclose(f);
	i2c = open("/dev/i2c-0", O_RDWR);
	if (i2c < 0 || ioctl(i2c, I2C_SLAVE_FORCE, 0x34)) { perror("i2c"); return 1; }
	dsi = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, mem, 0x14014000);
	if (dsi == MAP_FAILED || !on()) { puts("display off?"); return 1; }
	hfp0 = dsi[0x58 / 4]; ckl0 = dsi[0x64 / 4]; txrx0 = dsi[0x18 / 4];
	printf("hfp %x ckl %x txrx %x brightness %d\n", hfp0, ckl0, txrx0, bl0);
	if (hfp0 != 0xbc || ckl0 != 0xa38 || txrx0 != 0x1003c) { puts("unexpected timing"); return 1; }
	setvbuf(stdout, 0, _IOLBF, 0);
	memset(white, 0xff, sizeof(white));
	while (!stop && time(0) < end) {
		int v = (time(0) - start) / per % NVAR + 1;

		if (v != var) {
			variant(var, v);
			var = v;
			for (int y = 0; y < DH; y++)
				for (int x = 0; x < DW; x++)
					row[y][x] = digit(v, x, y);
			printf("%d at %ld\n", v, (long)(time(0) - start));
		}
		if (on()) {
			regs(var);
			find(active_fb());
			for (int b = 0; b < nbuf; b++) {
				for (int k = 0; k < 2; k++)
					for (int y = 0; y < H; y++)
						memcpy(px(b, k, y), white, sizeof(white));
				for (int y = 0; y < DH; y++)
					memcpy(box(b, y), row[y], sizeof(row[y]));
			}
		}
		usleep(20000);
	}
	variant(var, 0);
	if (on()) regs(0);
	for (int b = 0; b < nbuf; b++) {
		for (int k = 0; k < 2; k++)
			for (int y = 0; y < H; y++)
				memcpy(px(b, k, y), buf[b].old + (k * H + y) * W, W * 4);
		for (int y = 0; y < DH; y++)
			memcpy(box(b, y), buf[b].old + 2 * W * H + y * DW, DW * 4);
	}
	puts("restored");
	return 0;
}
