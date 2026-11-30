/*
 * wmtboot - minimal replacement for Android's /vendor/bin/wmt_loader.
 *
 * The stock loader talks to /dev/wmtdetect with ioctls (decoded from the
 * vendor module's gWmtDetectFops.unlocked_ioctl):
 *   0x80047700  mtk_wcn_wmt_chipid_query()   -> returns chip id
 *   0x40047701  mtk_wcn_wmt_set_chipid(arg)
 *   0x80047704  mtk_wcn_common_drv_init()    -> starts wmtd, creates /dev/stpwmt
 * After that, writing "1" to /dev/wmtWifi powers the MT6631 Wi-Fi core on and
 * the gen4m driver registers wlan0.
 */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <sys/ioctl.h>
#include <stdlib.h>

#define WMT_CHIPID_QUERY	0x80047700UL
#define WMT_SET_CHIPID		0x40047701UL
#define WMT_GET_SOC_CHIPID	0x80047703UL
#define WMT_COMMON_DRV_INIT	0x80047704UL

/* /dev/stpwmt: _IOW(0xa0, 5, int) -> set STP/HIF mode; 0x04 = STP_SDIO,
 * high nibble 0x2 = WMT_FM_COMM (the driver rejects anything else). */
#define WMT_IOCTL_SET_STP_MODE	0x4004a005UL
#define WMT_HIFCONF_SDIO_FMCOMM	0x24UL

/*
 * wmt_detect_set_chip_type() keeps the default COMBO type for 0x6620/0x6628/
 * 0x6630/0x6632 and treats everything else as an SoC. The COMBO path wires up
 * the (nonexistent) external combo stub and crashes on a NULL pinctrl, so the
 * SoC chip id must be set before the driver core is initialised.
 */

int main(int argc, char **argv)
{
	int fd, wfd, sfd;
	long id, r, soc;
	int do_init = 1, do_on = 1;
	unsigned long hifconf = WMT_HIFCONF_SDIO_FMCOMM;

	if (argc > 1 && !strcmp(argv[1], "init"))
		do_on = 0;
	else if (argc > 1 && !strcmp(argv[1], "on"))
		do_init = 0;

	if (argc > 2)
		hifconf = strtoul(argv[2], NULL, 0);

	if (!do_init)
		goto wifi_on;

	fd = open("/dev/wmtdetect", O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "open /dev/wmtdetect: %s\n", strerror(errno));
		return 1;
	}

	errno = 0;
	id = ioctl(fd, WMT_CHIPID_QUERY, 0);
	printf("chipid_query -> 0x%lx (errno %d)\n", id, errno);

	errno = 0;
	soc = ioctl(fd, WMT_GET_SOC_CHIPID, 0);
	printf("get_soc_chipid -> 0x%lx (errno %d)\n", soc, errno);

	if (soc <= 0)
		soc = 0x8168; /* MT8168 */

	errno = 0;
	r = ioctl(fd, WMT_SET_CHIPID, soc);
	printf("set_chipid(0x%lx) -> %ld (errno %d)\n", soc, r, errno);

	errno = 0;
	r = ioctl(fd, WMT_COMMON_DRV_INIT, 0);
	printf("common_drv_init -> %ld (errno %d)\n", r, errno);
	close(fd);

	sleep(1);

	sfd = open("/dev/stpwmt", O_RDWR);
	if (sfd < 0) {
		fprintf(stderr, "open /dev/stpwmt: %s\n", strerror(errno));
		return 1;
	}
	errno = 0;
	r = ioctl(sfd, WMT_IOCTL_SET_STP_MODE, hifconf);
	printf("set_stp_mode(0x%lx) -> %ld (errno %d)\n", hifconf, r, errno);
	close(sfd);

	sleep(1);

	if (!do_on)
		return 0;

wifi_on:
	wfd = open("/dev/wmtWifi", O_WRONLY);
	if (wfd < 0) {
		fprintf(stderr, "open /dev/wmtWifi: %s\n", strerror(errno));
		return 1;
	}
	errno = 0;
	r = write(wfd, "1", 1);
	printf("write /dev/wmtWifi \"1\" -> %ld (errno %d)\n", r, errno);
	close(wfd);

	return 0;
}
