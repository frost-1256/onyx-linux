/*
 * wmtboot - minimal replacement for Android's /vendor/bin/wmt_loader and
 * wmt_launcher on the Amazon Fire HD 8 (2020), MediaTek MT8168 (consys 8168).
 *
 * The stock vendor init runs, in this order (vendor/hw/init.connectivity.rc):
 *
 *   insmod wmt_drv.ko                       <- WMT core, /dev/wmtdetect
 *   wmt_loader                              <- chip detect, common_drv_init
 *   wmt_launcher -p /vendor/firmware/       <- /dev/stpwmt config
 *   on property:vendor.connsys.driver.ready=yes:
 *       insmod wmt_chrdev_wifi.ko
 *       insmod wlan_drv_<gen>.ko
 *   on property:wlan.driver.status=ok:
 *       write /dev/wmtWifi "1"
 *
 * The WLAN modules must not be loaded before the WMT core has been configured,
 * otherwise the gen4m driver binds to an uninitialised STP/HIF and the
 * connectivity MCU never answers.
 *
 * /dev/wmtdetect (mt8168_common, common_detect) - gWmtDetectFops:
 *   0x80047700  mtk_wcn_wmt_chipid_query()   -> returns chip id
 *   0x40047701  mtk_wcn_wmt_set_chipid(arg)
 *   0x80047703  wmt_plat_get_soc_chipid()
 *   0x80047705  sdio_detect_exit()           (unregister sdio-detect client)
 *   0x80047704  mtk_wcn_common_drv_init()    -> starts wmtd, creates /dev/stpwmt
 *
 * /dev/stpwmt (mt8168_common, wmt_dev.c) - WMT_unlocked_ioctl:
 *   0xc008a015  WMT_IOCTL_WMT_CFG_NAME   (char[NAME_MAX], WMT_SOC.cfg)
 *   0x4004a004  WMT_IOCTL_SET_PATCH_NAME (char[NAME_MAX], ROM patch file)
 *   0x4004a005  WMT_IOCTL_SET_STP_MODE   (int; low nibble: 3 = BTIF, 4 = SDIO)
 *   0x4008a01f  WMT_IOCTL_SET_ROM_PATCH_INFO (struct wmt_rom_patch_info)
 * Without the cfg/ROM patch ioctls the driver keeps its built-in default
 * "mt66xx_patch_hdr.bin", which does not exist on pmOS, so the ROM patch
 * download fails and the connectivity MCU never answers (poll 0x1D1E).
 *
 * /dev/wmtWifi (mt8168_wlan_adaptor, wmt_cdev_wifi.c): write "1" powers the
 * Wi-Fi core on.
 *
 * Usage: wmtboot [init|on|names|status] [hifconf] [firmware-dir]
 *   init    wmt_loader + wmt_launcher equivalent (default)
 *   on      only write "1" to /dev/wmtWifi
 *   names   only re-apply cfg/patch names and STP mode on /dev/stpwmt
 *   status  dump the WMT driver state from /proc/driver/wmt_dbg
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
/* _IOR(0x77,5) -> sdio_detect_exit(): unregister the sdio-detect client so
 * hif_sdio_init() inside common_drv_init can register its own driver instead
 * of failing with -EBUSY ("Driver 'mtk_sdio_client' is already registered"). */
#define WMT_MODULE_CLEANUP	0x80047705UL

#define WMT_SET_PATCH_NAME	0x4008a004UL	/* _IOW(0xa0,4,char*)  */
#define WMT_IOCTL_SET_STP_MODE	0x4004a005UL	/* _IOW(0xa0,5,int)    */
#define WMT_WMT_CFG_NAME	0xc008a015UL	/* _IOWR(0xa0,21,char*) */
#define WMT_SET_ROM_PATCH_INFO	0x4008a01fUL	/* _IOW(0xa0,31,char*) */

/* enum WMTDRV_TYPE_E (wmt_exp.h): BT=0 FM=1 GPS=2 WIFI=3 WMT=4 ANT=5 */
struct wmt_rom_patch_info {
	unsigned int type;
	unsigned char addRess[4];
	char patchName[256];
};

/* Low nibble of the STP-mode argument selects the transport. */
#define WMT_HIFCONF_BTIF	0x23UL
#define WMT_HIFCONF_SDIO	0x24UL

#define NAME_MAX_LEN 255

static const char *g_patchname = "soc1_0_patch_mcu_1a_1_hdr.bin";
static const char *g_cfgname = "WMT_SOC.cfg";

static const struct {
	unsigned int type;
	const char *file;
} g_rom_patches[] = {
	{ 0, "soc1_0_ram_bt_1a_1_hdr.bin" },		/* BT   */
	{ 3, "soc1_0_ram_wifi_1a_1_hdr.bin" },		/* WIFI */
	{ 4, "soc1_0_patch_mcu_1a_1_hdr.bin" },		/* WMT (MCU) */
};

/* common_drv_init() starts wmtd asynchronously, so the device node and the
 * worker are not there on the first open(). Retry instead of sleeping once. */
static int open_retry(const char *path, int flags, int tries)
{
	int fd, i;

	for (i = 0; i < tries; i++) {
		fd = open(path, flags);
		if (fd >= 0)
			return fd;
		if (errno != ENOENT && errno != ENODEV && errno != EAGAIN)
			return -1;
		usleep(100000);
	}
	return -1;
}

static void set_rom_patches(int fd, const char *dir)
{
	struct wmt_rom_patch_info info;
	char path[512];
	unsigned int i;
	long r;

	for (i = 0; i < sizeof(g_rom_patches) / sizeof(g_rom_patches[0]); i++) {
		snprintf(path, sizeof(path), "%s/%s", dir, g_rom_patches[i].file);
		if (access(path, R_OK)) {
			printf("rom_patch[%u](%s): missing\n",
			       g_rom_patches[i].type, path);
			continue;
		}

		memset(&info, 0, sizeof(info));
		info.type = g_rom_patches[i].type;
		/* request_firmware() resolves names inside /lib/firmware itself, so
		 * the patch name must be bare, not an absolute path. */
		snprintf(info.patchName, sizeof(info.patchName), "%s",
			 g_rom_patches[i].file);

		errno = 0;
		r = ioctl(fd, WMT_SET_ROM_PATCH_INFO, &info);
		printf("rom_patch[%u](%s) -> %ld (errno %d)\n",
		       info.type, info.patchName, r, errno);
	}
}

static void set_wmt_names(int fd)
{
	char buf[NAME_MAX_LEN + 1];
	long r;

	memset(buf, 0, sizeof(buf));
	snprintf(buf, sizeof(buf), "%s", g_cfgname);
	errno = 0;
	r = ioctl(fd, WMT_WMT_CFG_NAME, buf);
	printf("cfg_name(%s) -> %ld (errno %d)\n", buf, r, errno);

	memset(buf, 0, sizeof(buf));
	snprintf(buf, sizeof(buf), "%s", g_patchname);
	errno = 0;
	r = ioctl(fd, WMT_SET_PATCH_NAME, buf);
	printf("patch_name(%s) -> %ld (errno %d)\n", buf, r, errno);
}

static long set_stp_mode(int fd, unsigned long hifconf)
{
	long r;

	errno = 0;
	r = ioctl(fd, WMT_IOCTL_SET_STP_MODE, hifconf);
	printf("set_stp_mode(0x%lx) -> %ld (errno %d)\n", hifconf, r, errno);
	return r;
}

static int dump_status(void)
{
	static const char *paths[] = {
		"/proc/driver/wmt_dbg",
		"/proc/driver/wmt_aee",
	};
	char buf[4096];
	ssize_t n;
	int fd, i;

	for (i = 0; i < (int)(sizeof(paths) / sizeof(paths[0])); i++) {
		fd = open(paths[i], O_RDONLY);
		if (fd < 0) {
			printf("%s: %s\n", paths[i], strerror(errno));
			continue;
		}
		n = read(fd, buf, sizeof(buf) - 1);
		if (n > 0) {
			buf[n] = '\0';
			printf("=== %s\n%s\n", paths[i], buf);
		}
		close(fd);
	}
	return 0;
}

int main(int argc, char **argv)
{
	int fd, wfd, sfd;
	long id, r, soc;
	int do_init = 1, do_on = 1, do_status = 0;
	unsigned long hifconf = WMT_HIFCONF_BTIF;
	const char *dir = "/lib/firmware";

	if (argc > 1) {
		if (!strcmp(argv[1], "init")) {
			/* default */
		} else if (!strcmp(argv[1], "on")) {
			do_init = 0;
		} else if (!strcmp(argv[1], "names")) {
			do_init = 0;
			do_on = 0;
		} else if (!strcmp(argv[1], "status")) {
			do_init = 0;
			do_on = 0;
			do_status = 1;
		}
	}

	if (argc > 2)
		hifconf = strtoul(argv[2], NULL, 0);
	if (argc > 3)
		dir = argv[3];

	if (do_status)
		return dump_status();

	if (do_init) {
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

		/* In kernel mode wmt_drv already registered its SDIO driver, so the
		 * unregister/re-register pair below fails with -EBUSY. Each step can
		 * be skipped for testing. */
		if (!getenv("WMTBOOT_SKIP_CLEANUP")) {
			errno = 0;
			r = ioctl(fd, WMT_MODULE_CLEANUP, 0);
			printf("module_cleanup -> %ld (errno %d)\n", r, errno);
		}

		if (!getenv("WMTBOOT_SKIP_DRV_INIT")) {
			errno = 0;
			r = ioctl(fd, WMT_COMMON_DRV_INIT, 0);
			printf("common_drv_init -> %ld (errno %d)\n", r, errno);
		}
		close(fd);
	}

	/* File names and the STP transport are configured on /dev/stpwmt, which
	 * common_drv_init() creates from its worker thread. */
	sfd = open_retry("/dev/stpwmt", O_RDWR, 50);
	if (sfd < 0) {
		fprintf(stderr, "open /dev/stpwmt: %s\n", strerror(errno));
		return 1;
	}
	set_wmt_names(sfd);
	set_rom_patches(sfd, dir);

	if (do_init) {
		/* BTIF is the mode the stock launcher falls back to when neither
		 * WMT.cfg nor a command line is present. If this firmware build was
		 * compiled for the SDIO common interface the driver rejects it, so
		 * fall back to the SDIO+FMgmt value too. */
		if (set_stp_mode(sfd, hifconf) != 0 &&
		    hifconf == WMT_HIFCONF_BTIF)
			set_stp_mode(sfd, WMT_HIFCONF_SDIO);
	}
	close(sfd);

	if (!do_on)
		return 0;

	/* The adaptor creates /dev/wmtWifi when the chrdev module is loaded. */
	wfd = open_retry("/dev/wmtWifi", O_WRONLY, 50);
	if (wfd < 0) {
		fprintf(stderr, "open /dev/wmtWifi: %s\n", strerror(errno));
		return 1;
	}
	errno = 0;
	r = write(wfd, "1", 1);
	printf("write /dev/wmtWifi \"1\" -> %ld (errno %d)\n", r, errno);
	close(wfd);

	return r == 1 ? 0 : 1;
}
