/*
 * Vendor-kernel side of the panel comparison: show a raw 800x1280 BGRA picture
 * on /dev/fb0, or blank / unblank the panel.
 * Usage: fbshow show <pic.bgra> | blank | unblank | info
 */
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define W 800
#define H 1280
static uint32_t line[W];

int main(int argc, char **argv)
{
	struct fb_var_screeninfo v;
	struct fb_fix_screeninfo f;
	int fd = open("/dev/fb0", O_RDWR), in, r = 0;
	uint8_t *p;

	if (argc < 2 || fd < 0 || ioctl(fd, FBIOGET_VSCREENINFO, &v) || ioctl(fd, FBIOGET_FSCREENINFO, &f)) {
		perror("fb0");
		return 1;
	}
	printf("%ux%u virt %ux%u off %u bpp %u stride %u len %u r%u g%u b%u a%u\n", v.xres, v.yres,
	       v.xres_virtual, v.yres_virtual, v.yoffset, v.bits_per_pixel, f.line_length, f.smem_len,
	       v.red.offset, v.green.offset, v.blue.offset, v.transp.offset);
	if (!strcmp(argv[1], "blank")) {
		r = ioctl(fd, FBIOBLANK, FB_BLANK_POWERDOWN);
	} else if (!strcmp(argv[1], "unblank")) {
		r = ioctl(fd, FBIOBLANK, FB_BLANK_UNBLANK);
	} else if (!strcmp(argv[1], "show") && argc > 2) {
		if (v.bits_per_pixel != 32 || v.xres != W || v.yres != H || (in = open(argv[2], O_RDONLY)) < 0) {
			perror("picture");
			return 1;
		}
		p = mmap(0, f.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (p == MAP_FAILED) {
			perror("mmap");
			return 1;
		}
		for (int y = 0; y < H; y++) {
			if (read(in, line, sizeof(line)) != sizeof(line))
				break;
			for (int x = 0; x < W; x++) {
				uint32_t c = line[x];

				((volatile uint32_t *)(p + y * f.line_length))[x] = 0xffu << v.transp.offset |
					(c >> 16 & 0xff) << v.red.offset | (c >> 8 & 0xff) << v.green.offset |
					(c & 0xff) << v.blue.offset;
			}
		}
		v.yoffset = 0;
		/* the driver ignores the first pan after boot */
		for (int i = 0; i < 3; i++) {
			r = ioctl(fd, FBIOPAN_DISPLAY, &v);
			usleep(50000);
		}
	}
	if (r)
		perror(argv[1]);
	return !!r;
}
