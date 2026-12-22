#!/bin/busybox ash
# Diskless RAM-boot initramfs PID 1 for Amazon Fire HD 8 (2020) / onyx.
# Boots Omarchy A (or postmarketOS) with OpenRC entirely in RAM without
# touching userdata (mmcblk0p19) or flashing boot.
#
# Supported root sources (checked in order):
#   1. cmdline onyx_nfs=172.16.42.2:/export/omarchy   (Orchard-style USB NFSv4)
#   2. SD card /dev/mmcblk1p1: omarchy-rootfs.sqfs or omarchy-rootfs.tar.gz
#   3. USB HTTP stream from host http://172.16.42.2:8080/omarchy-rootfs.tar.gz

export PATH=/usr/bin:/bin:/usr/sbin:/sbin
/bin/busybox --install -s 2>/dev/null || true
/bin/busybox-extras --install -s 2>/dev/null || true

mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev 2>/dev/null || true
mkdir -p /dev/pts /run /tmp /sysroot /mnt/sd /mnt/vendor
mount -t devpts devpts /dev/pts 2>/dev/null || true
mount -t tmpfs tmpfs /run
mount -t tmpfs tmpfs /tmp

# Show boot progress on the tablet's framebuffer console as well as kmsg.
[ -c /dev/tty0 ] && exec >/dev/tty0 2>&1 </dev/tty0 || true

# Wake panel backlight immediately (kernel defaults to 78/255).
for bl in /sys/class/leds/lcd-backlight/brightness /sys/class/backlight/*/brightness; do
	[ -w "$bl" ] && printf '255' > "$bl" 2>/dev/null || true
done
[ -w /sys/class/graphics/fb0/blank ] && printf '0' > /sys/class/graphics/fb0/blank 2>/dev/null || true

log() {
	echo "[onyx-ram] $*" > /dev/kmsg 2>/dev/null || true
	echo "[onyx-ram] $*"
}

rescue_shell() {
	log "Dropping to RAM rescue shell (USB: 172.16.42.1)"
	while :; do /bin/sh -i || true; sleep 1; done
}

# Enable 2 GiB zram swap if CONFIG_ZRAM is present (lets 2.8 GiB Omarchy A fit in 3 GiB RAM).
if [ -e /sys/block/zram0/disksize ]; then
	echo 2147483648 > /sys/block/zram0/disksize 2>/dev/null && \
		mkswap /dev/zram0 >/dev/null 2>&1 && \
		swapon /dev/zram0 2>/dev/null && \
		log "zram0 swap enabled (2 GiB)"
fi

# Bring up configfs USB NCM (native on macOS/Linux) or RNDIS gadget on usb0 (172.16.42.1/24).
setup_usb_gadget() {
	modprobe libcomposite 2>/dev/null || true
	modprobe usb_f_ncm 2>/dev/null || true
	modprobe usb_f_rndis 2>/dev/null || true
	mount -t configfs none /sys/kernel/config 2>/dev/null || true
	G=/sys/kernel/config/usb_gadget/g1
	if [ -d /sys/kernel/config/usb_gadget ] && [ ! -d "$G" ]; then
		mkdir -p "$G" "$G/strings/0x409" "$G/configs/c.1/strings/0x409" 2>/dev/null || true
		echo 0x18d1 > "$G/idVendor" 2>/dev/null || true
		echo 0xd001 > "$G/idProduct" 2>/dev/null || true
		echo "onyx-ram" > "$G/strings/0x409/serialnumber" 2>/dev/null || true
		echo "Amazon" > "$G/strings/0x409/manufacturer" 2>/dev/null || true
		echo "Fire HD 8 RAM Boot" > "$G/strings/0x409/product" 2>/dev/null || true
		FUNC=""
		if mkdir -p "$G/functions/ncm.usb0" 2>/dev/null; then
			FUNC="ncm.usb0"
			echo "NCM" > "$G/configs/c.1/strings/0x409/configuration" 2>/dev/null || true
		elif mkdir -p "$G/functions/rndis.usb0" 2>/dev/null; then
			FUNC="rndis.usb0"
			echo "RNDIS" > "$G/configs/c.1/strings/0x409/configuration" 2>/dev/null || true
		fi
		[ -n "$FUNC" ] && ln -sf "$G/functions/$FUNC" "$G/configs/c.1/" 2>/dev/null || true
		UDC=$(ls /sys/class/udc 2>/dev/null | head -n 1)
		[ -n "$UDC" ] && echo "$UDC" > "$G/UDC" 2>/dev/null || true
	fi
	ip link set lo up 2>/dev/null || true
	i=0
	while [ $i -lt 30 ] && ! ip link show usb0 >/dev/null 2>&1; do
		sleep 0.1
		i=$((i + 1))
	done
	if ip link show usb0 >/dev/null 2>&1; then
		ip addr replace 172.16.42.1/24 dev usb0 2>/dev/null || true
		ip link set usb0 up 2>/dev/null || true
		log "usb0 up at 172.16.42.1/24 ($FUNC)"
	else
		log "usb0 did not appear (check UDC/configfs)"
	fi
}

# Copy stock Wi-Fi firmware and 4.14.87 vendor modules read-only from vendor (p18).
copy_vendor_assets() {
	VDEV=""
	for d in /dev/block/platform/bootdevice/by-name/vendor /dev/mmcblk0p18; do
		[ -b "$d" ] && VDEV="$d" && break
	done
	[ -n "$VDEV" ] || return 0
	if mount -t ext4 -o ro "$VDEV" /mnt/vendor 2>/dev/null; then
		mkdir -p /sysroot/lib/firmware /sysroot/lib/modules/4.14.87/vendor
		for f in WIFI_RAM_CODE_soc1_0_1a_1.bin soc1_0_ram_wifi_1a_1_hdr.bin \
		         soc1_0_ram_mcu_1a_1_hdr.bin soc1_0_patch_mcu_1a_1_hdr.bin \
		         soc1_0_ram_bt_1a_1_hdr.bin WMT_SOC.cfg goodix_firmware.bin; do
			[ -f "/mnt/vendor/firmware/$f" ] && cp "/mnt/vendor/firmware/$f" /sysroot/lib/firmware/ 2>/dev/null || true
		done
		for m in /mnt/vendor/lib/modules/*.ko /mnt/vendor/lib/modules/*/*.ko; do
			[ -f "$m" ] && cp "$m" /sysroot/lib/modules/4.14.87/vendor/ 2>/dev/null || true
		done
		umount /mnt/vendor 2>/dev/null || true
		log "copied vendor firmware/modules read-only from $VDEV"
	fi
}

setup_usb_gadget

# Parse kernel cmdline for onyx_nfs= or onyx_http=
ONYX_NFS=""
ONYX_HTTP=""
for arg in $(cat /proc/cmdline); do
	case "$arg" in
		onyx_nfs=*) ONYX_NFS="${arg#onyx_nfs=}" ;;
		onyx_http=*) ONYX_HTTP="${arg#onyx_http=}" ;;
	esac
done

MOUNTED=0

# 1. Orchard-style USB NFSv4 RAM boot
if [ -n "$ONYX_NFS" ]; then
	log "Mounting NFSv4 root: $ONYX_NFS"
	if mount -t nfs4 -o rw,nolock,vers=4.0,proto=tcp "$ONYX_NFS" /sysroot 2>/dev/null; then
		MOUNTED=1
	else
		log "NFS mount failed for $ONYX_NFS"
	fi
fi

# 2. SD card live image (squashfs + tmpfs overlay, or tar.gz into tmpfs)
if [ "$MOUNTED" -eq 0 ] && [ -b /dev/mmcblk1p1 ]; then
	if mount -o ro /dev/mmcblk1p1 /mnt/sd 2>/dev/null; then
		if [ -f /mnt/sd/omarchy-rootfs.sqfs ]; then
			mkdir -p /mnt/lower /mnt/upper
			mount -t tmpfs -o size=75% tmpfs /mnt/upper
			mkdir -p /mnt/upper/upper /mnt/upper/work
			if mount -t squashfs -o loop,ro /mnt/sd/omarchy-rootfs.sqfs /mnt/lower 2>/dev/null && \
			   mount -t overlay overlay -o lowerdir=/mnt/lower,upperdir=/mnt/upper/upper,workdir=/mnt/upper/work /sysroot 2>/dev/null; then
				log "Mounted squashfs+overlayfs from SD card into RAM"
				MOUNTED=1
			fi
		elif [ -f /mnt/sd/omarchy-rootfs.tar.gz ]; then
			log "Extracting SD card rootfs into tmpfs RAM..."
			mount -t tmpfs -o size=80%,mode=0755 tmpfs /sysroot
			if tar xzf /mnt/sd/omarchy-rootfs.tar.gz -C /sysroot; then
				MOUNTED=1
			fi
			umount /mnt/sd 2>/dev/null || true
		fi
	fi
fi

# 3. USB HTTP stream into tmpfs RAM (zero eMMC writes, no SD card needed)
if [ "$MOUNTED" -eq 0 ]; then
	URL="${ONYX_HTTP:-http://172.16.42.2:8080/omarchy-rootfs.tar.gz}"
	log "Waiting for rootfs stream at $URL..."
	mount -t tmpfs -o size=3500M,mode=0755 tmpfs /sysroot
	while [ "$MOUNTED" -eq 0 ]; do
		if wget -q -O - "$URL" 2>/dev/null | tar xzf - -C /sysroot 2>/dev/null; then
			if [ -x /sysroot/sbin/init ] || [ -x /sysroot/sbin/openrc-init ]; then
				log "Extracted USB HTTP rootfs into RAM"
				MOUNTED=1
				break
			fi
		fi
		sleep 2
	done
fi

if [ "$MOUNTED" -eq 0 ]; then
	log "No RAM rootfs source succeeded."
	rescue_shell
fi

# Ensure standard mount points and copy vendor Wi-Fi firmware read-only.
mkdir -p /sysroot/proc /sysroot/sys /sysroot/dev /sysroot/run /sysroot/tmp
chmod 1777 /sysroot/tmp
copy_vendor_assets

# Choose OpenRC init (prefer openrc-init, fall back to /sbin/init with /etc/inittab).
INIT_BIN="/sbin/init"
[ -x /sysroot/sbin/openrc-init ] && INIT_BIN="/sbin/openrc-init"
[ -x "/sysroot$INIT_BIN" ] || {
	log "Missing $INIT_BIN in /sysroot"
	rescue_shell
}

log "Switching root into RAM ($INIT_BIN)..."
umount /dev/pts 2>/dev/null || true
mount --move /dev /sysroot/dev 2>/dev/null || true
mount --move /proc /sysroot/proc 2>/dev/null || true
mount --move /sys /sysroot/sys 2>/dev/null || true
mount --move /run /sysroot/run 2>/dev/null || true

exec switch_root /sysroot "$INIT_BIN"
rescue_shell
