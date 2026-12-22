/*
 * Is the DSI starved while it scans out? Clears the sticky "buffer underrun"
 * (bit 12) and "input unfinished" (bit 14) bits of DSI_INTSTA, which mtk_dsi
 * does not use, and counts how often they come back; also counts the RDMA0
 * FIFO underflow status (bit 4), sampled between two of the driver's clears.
 * Only while the display is on. Usage: dsiwatch <seconds>
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <glob.h>

static int on(void)
{
	char v[8] = "";
	glob_t g;
	int f;

	if (glob("/sys/class/drm/card*-DSI-1/dpms", 0, 0, &g))
		return 0;
	f = open(g.gl_pathv[0], O_RDONLY);
	if (f >= 0) { if (read(f, v, 7) < 0) v[0] = 0; close(f); }
	globfree(&g);
	return !strncmp(v, "On", 2);
}

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
	int fd = open("/dev/mem", O_RDWR | O_SYNC), n = 0, un = 0, inp = 0, rd = 0, fr = 0;
	double end = now() + (argc > 1 ? atof(argv[1]) : 5), chk = 0;
	volatile uint32_t *dsi = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x14014000);
	volatile uint32_t *rdma = mmap(0, 4096, PROT_READ, MAP_SHARED, fd, 0x1400d000);

	if (dsi == MAP_FAILED || rdma == MAP_FAILED) { perror("/dev/mem"); return 1; }
	if (!on()) { puts("display off"); return 1; }
	printf("INTSTA at start %08x, RDMA status %08x\n", dsi[3], rdma[1]);
	while (now() < end) {
		if (now() > chk) { if (!on()) { puts("display went off"); break; } chk = now() + 0.05; }
		uint32_t s = dsi[3];

		if (s & 0x5000) {
			un += !!(s & 0x1000);
			inp += !!(s & 0x4000);
			dsi[3] = ~(s & 0x5000);	/* write 0 to clear */
		}
		rd += !!(rdma[1] & 0x10);
		fr += !!(rdma[1] & 0x4);
		n++;
		usleep(200);
	}
	printf("%d samples: dsi underrun %d, input unfinished %d, rdma underflow %d (frame end seen %d)\n",
	       n, un, inp, rd, fr);
	return 0;
}
