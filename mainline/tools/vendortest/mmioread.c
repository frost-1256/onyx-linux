/* Same output as regdump, from /proc/mmio: mmioread <phys> <len> [...] */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	int fd = open("/proc/mmio", O_RDONLY);
	uint32_t b[1024];

	if (fd < 0) { perror("/proc/mmio"); return 1; }
	for (int a = 1; a + 1 < argc; a += 2) {
		unsigned long p = strtoul(argv[a], 0, 0), end = p + strtoul(argv[a + 1], 0, 0);

		while (p < end) {
			unsigned long n = 4096 - (p & 4095);

			if (n > end - p)
				n = end - p;
			if (pread(fd, b, n, p) != (ssize_t)n) { perror("pread"); return 1; }
			for (unsigned long i = 0; i < n; i += 4)
				if (b[i / 4]) printf("%08lx %08x\n", p + i, b[i / 4]);
			p += n;
		}
	}
	return 0;
}
