/*
 * Paint the top right and bottom left corners of whatever is on screen white,
 * with the CPU only, so that the GPU has no part in what they show. Puts the
 * old pixels back at the end. Usage: cornertest /dev/dri/cardN <seconds>
 */
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <fcntl.h>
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

static struct { uint64_t ino; uint32_t pitch, w, h; uint32_t *p; uint32_t *old; } buf[MAXB];
static int fd, nbuf;
static volatile sig_atomic_t stop;

static void quit(int s) { (void)s; stop = 1; }

static uint32_t *px(int b, int corner, int y)
{
	return corner ? buf[b].p + (buf[b].h - H + y) * (buf[b].pitch / 4)
		      : buf[b].p + y * (buf[b].pitch / 4) + buf[b].w - W;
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
	buf[n].old = malloc(2 * W * H * 4);
	for (int k = 0; k < 2; k++)
		for (int y = 0; y < H; y++)
			memcpy(buf[n].old + (k * H + y) * W, px(n, k, y), W * 4);
	printf("buffer %d: %ux%u\n", n, f.width, f.height);
out:
	ioctl(fd, DRM_IOCTL_GEM_CLOSE, &c);
	return n;
}

int main(int argc, char **argv)
{
	time_t end = time(0) + (argc > 2 ? atoi(argv[2]) : 10);
	struct drm_set_client_cap cap = { .capability = DRM_CLIENT_CAP_UNIVERSAL_PLANES, .value = 1 };
	uint32_t white[W];

	if (argc < 2 || (fd = open(argv[1], O_RDWR | O_CLOEXEC)) < 0) { perror("open"); return 1; }
	ioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
	ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &cap);
	signal(SIGTERM, quit); signal(SIGINT, quit); signal(SIGHUP, SIG_IGN);
	memset(white, 0xff, sizeof(white));
	while (!stop && time(0) < end) {
		find(active_fb());
		for (int b = 0; b < nbuf; b++)
			for (int k = 0; k < 2; k++)
				for (int y = 0; y < H; y++)
					memcpy(px(b, k, y), white, sizeof(white));
		usleep(15000);
	}
	for (int b = 0; b < nbuf; b++)
		for (int k = 0; k < 2; k++)
			for (int y = 0; y < H; y++)
				memcpy(px(b, k, y), buf[b].old + (k * H + y) * W, W * 4);
	printf("%d buffers painted\n", nbuf);
	return 0;
}
