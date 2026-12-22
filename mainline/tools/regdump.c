/* Read-only MMIO dump through /dev/mem: regdump <phys> <len> [<phys> <len>...] */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

int main(int argc, char **argv)
{
	int fd = open("/dev/mem", O_RDONLY | O_SYNC);

	if (fd < 0) { perror("/dev/mem"); return 1; }
	for (int a = 1; a + 1 < argc; a += 2) {
		unsigned long p = strtoul(argv[a], 0, 0), n = strtoul(argv[a + 1], 0, 0);
		unsigned long off = p & 0xfff;
		volatile uint32_t *m = mmap(0, off + n, PROT_READ, MAP_SHARED, fd, p - off);

		if (m == MAP_FAILED) { perror(argv[a]); return 1; }
		for (unsigned long i = 0; i < n; i += 4) {
			uint32_t v = m[(off + i) / 4];

			if (v) printf("%08lx %08x\n", p + i, v);
		}
		munmap((void *)m, off + n);
	}
	return 0;
}
