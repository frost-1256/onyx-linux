// SPDX-License-Identifier: MIT
/*
 * stpbt-bridge: expose the MediaTek CONSYS Bluetooth core to BlueZ.
 *
 * The stock bt_drv.ko (FireOS vendor, 4.14.87) provides /dev/stpbt, a
 * character device that carries H:4 framed HCI traffic (packet type byte
 * first) to and from the connectivity MCU over STP/BTIF. Opening it powers
 * the BT function on through WMT (which also downloads the BT RAM patch).
 * Android's HAL simply hands that fd to its H:4 transport.
 *
 * Linux has no HCI driver for it, so this daemon creates a virtual HCI
 * controller with /dev/vhci and copies packets in both directions:
 *
 *   vhci  -> stpbt : one read() on vhci returns exactly one H:4 packet,
 *                    written to stpbt as-is.
 *   stpbt -> vhci  : stpbt is a byte stream; it is re-framed into whole H:4
 *                    packets because vhci accepts exactly one per write().
 *
 * Before the virtual controller is created, the BD address can be programmed
 * with the MediaTek vendor command 0xFC1A. The address comes from
 * -a XX:XX:XX:XX:XX:XX, or from /proc/idme/bt_mac_addr (12 hex digits, what
 * FireOS' btmac reads). Without either, the controller's eFUSE default stays.
 *
 * Exits non-zero on any I/O error (e.g. a WMT whole-chip reset), so the
 * supervisor can restart it; hci0 disappears and comes back with it.
 *
 * -t is a probe mode for bring-up: it sends HCI Reset, Read Local Version
 * and Read BD_ADDR straight to /dev/stpbt, prints the results and exits
 * without touching /dev/vhci.
 *
 * -w FILE waits (up to 300 s) for FILE before touching /dev/stpbt.
 *
 * Build: $CC -static -O2 -Wall -o stpbt-bridge stpbt-bridge.c -lpthread
 */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define H4_CMD 0x01
#define H4_ACL 0x02
#define H4_SCO 0x03
#define H4_EVT 0x04
#define H4_ISO 0x05
#define HCI_VENDOR_PKT 0xff
#define HCI_PRIMARY 0x00

#define BUF_SZ 4096

static const char *stp_path = "/dev/stpbt";
static const char *vhci_path = "/dev/vhci";
static int stp_fd = -1, vhci_fd = -1;
static int verbose;

static void logmsg(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	fputs("stpbt-bridge: ", stderr);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
	va_end(ap);
}

static void dump(const char *dir, const uint8_t *p, size_t n)
{
	size_t i;

	if (!verbose)
		return;
	fprintf(stderr, "%s", dir);
	for (i = 0; i < n && i < 32; i++)
		fprintf(stderr, " %02x", p[i]);
	fprintf(stderr, n > 32 ? " ...\n" : "\n");
}

static int write_all(int fd, const uint8_t *p, size_t n)
{
	while (n) {
		ssize_t w = write(fd, p, n);

		if (w < 0) {
			if (errno == EINTR || errno == EAGAIN) {
				usleep(1000);
				continue;
			}
			return -1;
		}
		if (w == 0) {
			/* bt_drv: STP TX queue full ("no space is available") */
			usleep(1000);
			continue;
		}
		p += w;
		n -= (size_t)w;
	}
	return 0;
}

/* Total length of the H:4 packet at p (type byte included), 0 if the header
 * is not complete yet, -1 if the type byte is not a known packet type. */
static long h4_len(const uint8_t *p, size_t have)
{
	if (have < 1)
		return 0;
	switch (p[0]) {
	case H4_EVT:
		return have < 3 ? 0 : 3 + p[2];
	case H4_ACL:
		return have < 5 ? 0 : 5 + (p[3] | (p[4] << 8));
	case H4_SCO:
		return have < 4 ? 0 : 4 + p[3];
	case H4_ISO:
		return have < 5 ? 0 : 5 + ((p[3] | (p[4] << 8)) & 0x3fff);
	default:
		return -1;
	}
}

/* Read one complete H:4 packet from stpbt into pkt (blocking). */
struct reframer {
	uint8_t buf[BUF_SZ * 2];
	size_t have;
};

static long stp_next_packet(struct reframer *r, uint8_t *pkt, int timeout_ms)
{
	for (;;) {
		long len = h4_len(r->buf, r->have);

		if (len < 0) {
			logmsg("dropping unexpected byte 0x%02x from stpbt", r->buf[0]);
			memmove(r->buf, r->buf + 1, --r->have);
			continue;
		}
		if (len > 0 && (size_t)len > sizeof(r->buf)) {
			logmsg("oversized packet (%ld bytes), resyncing", len);
			r->have = 0;
			continue;
		}
		if (len > 0 && r->have >= (size_t)len) {
			memcpy(pkt, r->buf, len);
			r->have -= len;
			memmove(r->buf, r->buf + len, r->have);
			return len;
		}
		/*
		 * Always poll, also without a timeout: a blocking read can be
		 * woken by a stale event flag in bt_drv while its queue is
		 * empty, and then fails with EIO. poll looks at the queue.
		 */
		{
			struct pollfd pfd = { .fd = stp_fd, .events = POLLIN };
			int pr = poll(&pfd, 1, timeout_ms);

			if (pr == 0)
				return 0;
			if (pr < 0) {
				if (errno == EINTR)
					continue;
				return -1;
			}
		}
		ssize_t n = read(stp_fd, r->buf + r->have, sizeof(r->buf) - r->have);

		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN)
				continue;
			return -1;
		}
		if (n == 0) {
			/* bt_drv returns 0 when it has nothing; avoid spinning */
			usleep(2000);
			continue;
		}
		r->have += (size_t)n;
	}
}

static struct reframer rx;

static int parse_bdaddr(const char *s, uint8_t out[6])
{
	unsigned int b[6];
	char hex[13];
	int i, j = 0;

	if (sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x", &b[0], &b[1], &b[2], &b[3],
		   &b[4], &b[5]) == 6)
		goto ok;
	for (i = 0; s[i] && j < 12; i++)
		if (isxdigit((unsigned char)s[i]))
			hex[j++] = s[i];
	hex[j] = 0;
	if (j != 12 || sscanf(hex, "%2x%2x%2x%2x%2x%2x", &b[0], &b[1], &b[2],
			      &b[3], &b[4], &b[5]) != 6)
		return -1;
ok:
	for (i = 0; i < 6; i++)
		out[i] = (uint8_t)b[i];
	for (i = 0; i < 6; i++)
		if (out[i] != 0x00 && out[i] != 0xff)
			return 0;
	return -1; /* all zero / all ones: not a real address */
}

static int idme_bdaddr(uint8_t out[6])
{
	char line[64] = "";
	FILE *f = fopen("/proc/idme/bt_mac_addr", "r");

	if (!f)
		return -1;
	if (!fgets(line, sizeof(line), f))
		line[0] = 0;
	fclose(f);
	return parse_bdaddr(line, out);
}

/* Send a command straight to the controller (before vhci exists) and wait
 * for its Command Complete / Command Status. Returns the status byte. */
static int raw_cmd(uint16_t opcode, const uint8_t *param, uint8_t plen)
{
	uint8_t pkt[260], ev[BUF_SZ * 2];
	struct timespec t0, t;

	pkt[0] = H4_CMD;
	pkt[1] = opcode & 0xff;
	pkt[2] = opcode >> 8;
	pkt[3] = plen;
	memcpy(pkt + 4, param, plen);
	dump("cmd>", pkt, 4 + plen);
	if (write_all(stp_fd, pkt, 4 + plen) < 0)
		return -1;

	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (;;) {
		long n = stp_next_packet(&rx, ev, 500);

		if (n < 0)
			return -1;
		if (n > 0) {
			dump("evt<", ev, n);
			/* Command Complete: 04 0e len ncmd opL opH status */
			if (ev[0] == H4_EVT && ev[1] == 0x0e && n >= 7 &&
			    (ev[4] | (ev[5] << 8)) == opcode)
				return ev[6];
			/* Command Status: 04 0f len status ncmd opL opH */
			if (ev[0] == H4_EVT && ev[1] == 0x0f && n >= 7 &&
			    (ev[5] | (ev[6] << 8)) == opcode)
				return ev[3];
		}
		clock_gettime(CLOCK_MONOTONIC, &t);
		if (t.tv_sec - t0.tv_sec >= 3) {
			errno = ETIMEDOUT;
			return -1;
		}
	}
}

/* Like raw_cmd(), but keeps the Command Complete event for the caller. */
static long raw_cmd_resp(uint16_t opcode, uint8_t *ev, size_t evsz)
{
	uint8_t pkt[4] = { H4_CMD, opcode & 0xff, opcode >> 8, 0 };
	static uint8_t buf[BUF_SZ * 2];
	int tries;

	dump("cmd>", pkt, 4);
	if (write_all(stp_fd, pkt, 4) < 0)
		return -1;
	for (tries = 0; tries < 6; tries++) {
		long n = stp_next_packet(&rx, buf, 500);

		if (n < 0)
			return -1;
		if (n == 0)
			continue;
		dump("evt<", buf, n);
		if (buf[0] == H4_EVT && buf[1] == 0x0e && n >= 7 &&
		    (buf[4] | (buf[5] << 8)) == opcode) {
			if ((size_t)n > evsz)
				n = (long)evsz;
			memcpy(ev, buf, n);
			return n;
		}
	}
	errno = ETIMEDOUT;
	return -1;
}

static int run_probe(void)
{
	uint8_t ev[64];
	long n;

	n = raw_cmd_resp(0x0c03, ev, sizeof(ev)); /* HCI_Reset */
	printf("reset: %s (status %d)\n", n > 0 ? "ok" : strerror(errno),
	       n > 0 ? ev[6] : -1);
	n = raw_cmd_resp(0x1001, ev, sizeof(ev)); /* Read_Local_Version */
	if (n >= 15)
		printf("version: HCI %u rev 0x%04x LMP %u manufacturer 0x%04x subver 0x%04x\n",
		       ev[7], ev[8] | (ev[9] << 8), ev[10], ev[11] | (ev[12] << 8),
		       ev[13] | (ev[14] << 8));
	else
		printf("version: failed (%s)\n", strerror(errno));
	n = raw_cmd_resp(0x1009, ev, sizeof(ev)); /* Read_BD_ADDR */
	if (n >= 13)
		printf("bdaddr: %02X:%02X:%02X:%02X:%02X:%02X\n", ev[12], ev[11],
		       ev[10], ev[9], ev[8], ev[7]);
	else
		printf("bdaddr: failed (%s)\n", strerror(errno));
	return n >= 13 ? 0 : 1;
}

static void *stp_to_vhci(void *unused)
{
	static uint8_t pkt[BUF_SZ * 2];

	(void)unused;
	for (;;) {
		long n = stp_next_packet(&rx, pkt, -1);

		if (n <= 0) {
			logmsg("stpbt read failed: %s", strerror(errno));
			exit(2);
		}
		dump("rx<", pkt, n);
		if (write_all(vhci_fd, pkt, n) < 0) {
			logmsg("vhci write failed: %s", strerror(errno));
			exit(3);
		}
	}
	return NULL;
}

static void usage(void)
{
	fprintf(stderr,
		"usage: stpbt-bridge [-v] [-a XX:XX:XX:XX:XX:XX] [-s /dev/stpbt]\n"
		"                    [-w ready-file] [-t]\n");
	exit(1);
}

int main(int argc, char **argv)
{
	static uint8_t pkt[BUF_SZ];
	const char *addr_arg = NULL, *wait_file = NULL;
	uint8_t bd[6];
	pthread_t th;
	int opt, i, probe = 0;

	while ((opt = getopt(argc, argv, "va:s:w:t")) != -1) {
		switch (opt) {
		case 'v': verbose = 1; break;
		case 'a': addr_arg = optarg; break;
		case 's': stp_path = optarg; break;
		case 'w': wait_file = optarg; break;
		case 't': probe = 1; verbose = 1; break;
		default: usage();
		}
	}

	/* mtk-wifi boots the connectivity MCU in the background and touches the
	 * ready file once WMT/STP is up; powering BT on before that races the
	 * MCU init. */
	if (wait_file) {
		for (i = 0; i < 300 && access(wait_file, F_OK); i++) {
			if (i == 0)
				logmsg("waiting for %s", wait_file);
			sleep(1);
		}
		if (access(wait_file, F_OK)) {
			logmsg("%s never appeared, giving up", wait_file);
			return 1;
		}
	}

	/* bt_drv's open() powers the BT core on via WMT; it fails while the
	 * connectivity MCU is still booting, so retry for a while. */
	for (i = 0; i < 60; i++) {
		stp_fd = open(stp_path, O_RDWR | O_NOCTTY);
		if (stp_fd >= 0)
			break;
		if (i == 0)
			logmsg("waiting for %s: %s", stp_path, strerror(errno));
		sleep(1);
	}
	if (stp_fd < 0) {
		logmsg("cannot open %s: %s", stp_path, strerror(errno));
		return 1;
	}

	/* Discard anything the firmware queued during power-on. */
	{
		long n;

		while ((n = stp_next_packet(&rx, pkt, 200)) > 0)
			dump("boot<", pkt, n);
		if (n < 0) {
			logmsg("stpbt read failed: %s", strerror(errno));
			return 1;
		}
	}

	if (probe)
		return run_probe();

	if ((addr_arg && parse_bdaddr(addr_arg, bd) == 0) ||
	    (!addr_arg && idme_bdaddr(bd) == 0)) {
		uint8_t le[6];
		int st;

		for (i = 0; i < 6; i++)
			le[i] = bd[5 - i];
		st = raw_cmd(0xfc1a, le, 6);
		if (st == 0)
			logmsg("BD address set to %02X:%02X:%02X:%02X:%02X:%02X",
			       bd[0], bd[1], bd[2], bd[3], bd[4], bd[5]);
		else
			logmsg("setting BD address failed (%d%s%s)", st,
			       st < 0 ? ", " : "", st < 0 ? strerror(errno) : "");
	} else if (addr_arg) {
		logmsg("invalid address '%s', keeping the controller default",
		       addr_arg);
	}

	vhci_fd = open(vhci_path, O_RDWR);
	if (vhci_fd < 0) {
		logmsg("cannot open %s: %s (CONFIG_BT_HCIVHCI?)", vhci_path,
		       strerror(errno));
		return 1;
	}
	{
		uint8_t create[2] = { HCI_VENDOR_PKT, HCI_PRIMARY };
		uint8_t resp[4];

		if (write_all(vhci_fd, create, sizeof(create)) < 0 ||
		    read(vhci_fd, resp, sizeof(resp)) != 4 ||
		    resp[0] != HCI_VENDOR_PKT) {
			logmsg("vhci create failed: %s", strerror(errno));
			return 1;
		}
		logmsg("bridging %s <-> hci%u", stp_path, resp[2] | (resp[3] << 8));
	}

	if (pthread_create(&th, NULL, stp_to_vhci, NULL)) {
		logmsg("pthread_create failed");
		return 1;
	}

	for (;;) {
		ssize_t n = read(vhci_fd, pkt, sizeof(pkt));

		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN)
				continue;
			logmsg("vhci read failed: %s", strerror(errno));
			return 3;
		}
		if (n == 0)
			continue;
		if (pkt[0] == HCI_VENDOR_PKT)
			continue; /* vhci-internal, not for the controller */
		dump("tx>", pkt, n);
		if (write_all(stp_fd, pkt, n) < 0) {
			logmsg("stpbt write failed: %s", strerror(errno));
			return 2;
		}
	}
}
