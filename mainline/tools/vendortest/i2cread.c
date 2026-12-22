/* Byte registers of an I2C chip that a driver owns: i2cread /dev/i2c-N <addr> <first> <last> */
#include <fcntl.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>

int main(int argc, char **argv)
{
	int fd = argc > 4 ? open(argv[1], O_RDWR) : -1, addr;

	if (fd < 0) { perror("i2c"); return 1; }
	addr = strtoul(argv[2], 0, 0);
	for (int r = strtoul(argv[3], 0, 0); r <= (int)strtoul(argv[4], 0, 0); r++) {
		uint8_t reg = r, v = 0;
		struct i2c_msg m[2] = { { addr, 0, 1, &reg }, { addr, I2C_M_RD, 1, &v } };
		struct i2c_rdwr_ioctl_data d = { m, 2 };

		if (ioctl(fd, I2C_RDWR, &d) < 0)
			printf("%x: XX\n", r);
		else
			printf("%x: %02x\n", r, v);
	}
	return 0;
}
