/*
 * Does anything write to the framebuffer while the panel is reading it?
 * OVL layer 0's address register tells which buffer is on screen; checksums of
 * some of its rows, taken twice while the register does not change, must match.
 * The display may go off meanwhile if its power domain is kept on:
 *   echo on > /sys/devices/platform/soc/14003000.larb/power/control
 * Usage: scanwatch /dev/dri/cardN <seconds> [touchscreen event node]
 *   with a node, it swipes up and down on it all the time to keep the UI moving:
 *   real input for whatever is on screen, so never while somebody uses it
 */
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <fcntl.h>
#include <linux/input.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define OVL 0x1400b000
#define L0_ADDR 0xf40
#define MAXB 16
#define STEP 20			/* check every 20th row */

static int fd, tfd = -1;
static volatile uint32_t *ovl;
static struct { uint32_t addr, pitch, h; uint64_t ino; int checks, bad; uint8_t *p; } buf[MAXB];
static int nbuf;

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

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

/* The same dma-buf inode means the same buffer, whatever its handle or fb id */
static uint64_t bo_ino(uint32_t handle)
{
	struct drm_prime_handle ph = { .handle = handle, .flags = DRM_CLOEXEC };
	struct stat st = { 0 };

	if (ioctl(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &ph))
		return 0;
	fstat(ph.fd, &st);
	close(ph.fd);
	return st.st_ino;
}

/*
 * The plane state is ahead of the hardware while frames flow, and fb ids are
 * reused, so pair an address with a buffer only after 150 ms without a flip.
 */
static int learn(void)
{
	uint32_t a = ovl[L0_ADDR / 4], id;
	struct drm_mode_fb_cmd2 f = { 0 };
	struct drm_mode_map_dumb m = { 0 };
	uint64_t ino;

	for (int i = 0; i < 30; i++) {
		usleep(5000);
		if (ovl[L0_ADDR / 4] != a)
			return 0;
	}
	id = active_fb();
	f.fb_id = id;
	if (!id || ioctl(fd, DRM_IOCTL_MODE_GETFB2, &f))
		return 0;
	usleep(50000);
	ino = bo_ino(f.handles[0]);
	if (ovl[L0_ADDR / 4] != a || !ino)
		return 0;
	for (int i = 0; i < nbuf; i++) {
		if (buf[i].addr == a && buf[i].ino == ino)
			return 0;
		if (buf[i].addr == a || buf[i].ino == ino) {
			printf("buffers were replaced, starting over\n");
			nbuf = 0;
		}
	}
	m.handle = f.handles[0];
	if (nbuf == MAXB || ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &m))
		return 0;
	buf[nbuf].p = mmap(0, (size_t)f.pitches[0] * f.height, PROT_READ, MAP_SHARED, fd, m.offset);
	if (buf[nbuf].p == MAP_FAILED)
		return 0;
	buf[nbuf].addr = a; buf[nbuf].ino = ino; buf[nbuf].pitch = f.pitches[0]; buf[nbuf].h = f.height;
	printf("buffer %d: inode %llu at %08x\n", nbuf, (unsigned long long)ino, a);
	return ++nbuf;
}

/* The registers may only be read while the display is powered */
static int powered(const char *card)
{
	char path[96], v[8] = "";
	int f;

	snprintf(path, sizeof(path), "/sys/class/drm/%s-DSI-1/dpms", strrchr(card, '/') + 1);
	f = open(path, O_RDONLY);
	if (f < 0 || read(f, v, sizeof(v) - 1) < 0)
		v[0] = 0;
	close(f);
	return !strncmp(v, "On", 2);
}

static void ev(int type, int code, int value)
{
	struct input_event e = { .type = type, .code = code, .value = value };

	if (write(tfd, &e, sizeof(e)) < 0)
		perror("touch");
}

static void *swipe(void *arg)
{
	(void)arg;
	for (int n = 0;; n++) {
		int up = !(n & 1);

		ev(EV_ABS, ABS_MT_SLOT, 0);
		ev(EV_ABS, ABS_MT_TRACKING_ID, 100 + n);
		for (int i = 0; i <= 40; i++) {
			ev(EV_ABS, ABS_MT_POSITION_X, 400);
			ev(EV_ABS, ABS_MT_POSITION_Y, up ? 1000 - i * 15 : 400 + i * 15);
			if (!i)
				ev(EV_KEY, BTN_TOUCH, 1);
			ev(EV_SYN, SYN_REPORT, 0);
			usleep(16000);
		}
		ev(EV_ABS, ABS_MT_TRACKING_ID, -1);
		ev(EV_KEY, BTN_TOUCH, 0);
		ev(EV_SYN, SYN_REPORT, 0);
		usleep(500000);
	}
	return NULL;
}

static void sums(int b, uint32_t *s)
{
	static uint8_t row[16384];

	for (uint32_t y = 0, i = 0; y < buf[b].h; y += STEP, i++) {
		uint32_t h = 2166136261u, *w = (uint32_t *)row;

		memcpy(row, buf[b].p + (size_t)y * buf[b].pitch, buf[b].pitch);
		for (uint32_t k = 0; k < buf[b].pitch / 4; k++)
			h = (h ^ w[k]) * 16777619u;
		s[i] = h;
	}
}

int main(int argc, char **argv)
{
	struct drm_set_client_cap cap = { DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1 };
	uint32_t s1[128], s2[128], last = 0;
	int checks = 0, bad = 0, flips = 0, unknown = 0, shown = 0, off = 0;
	double end, since = 0, learned = 0, start = now();
	pthread_t th;
	int mem;

	setvbuf(stdout, NULL, _IOLBF, 0);
	fd = argc > 2 ? open(argv[1], O_RDWR) : -1;
	mem = open("/dev/mem", O_RDONLY | O_SYNC);
	if (fd < 0 || mem < 0) { perror("open"); return 1; }
	ovl = mmap(0, 4096, PROT_READ, MAP_SHARED, mem, OVL);
	if (ovl == MAP_FAILED) { perror("ovl"); return 1; }
	ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &cap);
	if (argc > 3) {
		tfd = open(argv[3], O_RDWR);
		if (tfd >= 0)
			pthread_create(&th, NULL, swipe, NULL);
	}
	for (end = now() + atof(argv[2]); now() < end;) {
		uint32_t a;
		int b = -1, d = 0, first = -1, lastrow = -1;

		if (!powered(argv[1])) {
			if (!off) { off = 1; printf("%.1f s: display off\n", now() - start); }
			usleep(100000);
			continue;
		}
		if (off) { off = 0; usleep(300000); printf("%.1f s: display on\n", now() - start); shown = 0; }
		a = ovl[L0_ADDR / 4];
		if (a != last) { flips++; last = a; since = now(); }
		for (int i = 0; i < nbuf; i++)
			if (buf[i].addr == a)
				b = i;
		if (b < 0 || (since < now() - 1 && learned < now() - 1)) {
			unknown += b < 0;
			learned = now();
			learn();
			continue;
		}
		sums(b, s1);
		usleep(1000);
		sums(b, s2);
		if (ovl[L0_ADDR / 4] != a)
			continue;
		checks++;
		buf[b].checks++;
		for (uint32_t i = 0; i < buf[b].h / STEP; i++)
			if (s1[i] != s2[i]) { d++; if (first < 0) first = i * STEP; lastrow = i * STEP; }
		if (d) {
			bad++;
			buf[b].bad++;
			if (shown++ < 12)
				printf("%.1f s: %08x changed on screen: %d rows, %d-%d, %.1f ms after the flip\n",
				       now() - start, a, d, first, lastrow, (now() - since) * 1000);
		}
	}
	printf("%d flips seen, %d checks, %d with the shown buffer being written, %d unknown\n",
	       flips, checks, bad, unknown);
	for (int i = 0; i < nbuf; i++)
		printf("  %08x: %d checks, %d bad\n", buf[i].addr, buf[i].checks, buf[i].bad);
	return 0;
}
