/*
 * Dump what the panel scans out: the framebuffer of the active primary plane,
 * read from DRAM through the KMS driver's own (write-combined) mapping, so
 * GPU or CPU caches that were not written back show up as stale pixels.
 * Usage: fbdump /dev/dri/cardN <prefix> [seconds]
 *   without seconds: one frame, <prefix>-000.ppm
 *   with seconds: every new frame that stayed on screen, unchanged, for two
 *   copies in a row. A frame caught while it is being drawn is not saved, only
 *   counted.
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
#include <time.h>
#include <unistd.h>

static int fd;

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

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static size_t grab(uint32_t id, struct drm_mode_fb_cmd2 *f, uint8_t **out)
{
	struct drm_mode_map_dumb m = { 0 };
	struct drm_gem_close c = { 0 };
	size_t n = 0;
	uint8_t *b;

	memset(f, 0, sizeof(*f));
	f->fb_id = id;
	if (ioctl(fd, DRM_IOCTL_MODE_GETFB2, f))
		return 0;
	m.handle = c.handle = f->handles[0];
	if (!ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &m)) {
		n = f->offsets[0] + (size_t)f->pitches[0] * f->height;
		b = mmap(0, n, PROT_READ, MAP_SHARED, fd, m.offset);
		if (b == MAP_FAILED) {
			n = 0;
		} else {
			*out = realloc(*out, n);
			memcpy(*out, b, n);
			munmap(b, n);
		}
	}
	ioctl(fd, DRM_IOCTL_GEM_CLOSE, &c);
	return n;
}

static void save(const char *prefix, int k, struct drm_mode_fb_cmd2 *f, uint8_t *c)
{
	uint8_t *row = malloc(f->width * 3);
	char name[256];
	FILE *o;

	snprintf(name, sizeof(name), "%s-%03d.ppm", prefix, k);
	o = fopen(name, "wb");
	if (!o) { perror(name); exit(1); }
	fprintf(o, "P6\n%u %u\n255\n", f->width, f->height);
	for (unsigned y = 0; y < f->height; y++) {
		uint8_t *s = c + f->offsets[0] + (size_t)y * f->pitches[0];

		for (unsigned x = 0; x < f->width; x++) {
			row[x * 3] = s[x * 4 + 2];
			row[x * 3 + 1] = s[x * 4 + 1];
			row[x * 3 + 2] = s[x * 4];
		}
		fwrite(row, 3, f->width, o);
	}
	fclose(o);
	free(row);
}

int main(int argc, char **argv)
{
	struct drm_set_client_cap cap = { DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1 };
	struct drm_mode_fb_cmd2 f, g;
	uint8_t *a = NULL, *b = NULL, *last = NULL;
	int k = 0, moving = 0, polls = 0;
	double end, t, copy = 0;

	fd = argc > 2 ? open(argv[1], O_RDWR) : -1;
	if (fd < 0) { perror("open"); return 1; }
	ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &cap);
	if (argc < 4) {
		uint32_t id = active_fb();

		if (!id || !grab(id, &f, &a)) { fprintf(stderr, "nothing on screen\n"); return 1; }
		printf("fb %u %ux%u %.4s pitch %u mod %llx\n", id, f.width, f.height,
		       (char *)&f.pixel_format, f.pitches[0], (unsigned long long)f.modifier[0]);
		save(argv[2], 0, &f, a);
		return 0;
	}
	for (end = now() + atof(argv[3]); now() < end && k < 150; polls++) {
		uint32_t id = active_fb();
		size_t n;

		if (!id) { usleep(50000); continue; }
		t = now();
		n = grab(id, &f, &a);
		copy += now() - t;
		if (last && n && !memcmp(a, last, n)) { usleep(5000); continue; }
		if (!n || grab(id, &g, &b) != n || memcmp(a, b, n) || active_fb() != id) { moving++; continue; }
		save(argv[2], k++, &f, a);
		last = realloc(last, n);
		memcpy(last, a, n);
	}
	printf("%d polls, %.1f ms per copy, %d saved, %d still being drawn\n", polls,
	       polls ? copy * 1000 / polls : 0, k, moving);
	return 0;
}
