#!/bin/busybox ash
# Standalone eMMC disk-boot initramfs PID 1 for Amazon Fire HD 8 (2020) / onyx.
# Mounts /dev/mmcblk0p19 (userdata, ext4) and switch_roots into Omarchy A + OpenRC.

export PATH=/usr/bin:/bin:/usr/sbin:/sbin
/bin/busybox --install -s 2>/dev/null || true
/bin/busybox-extras --install -s 2>/dev/null || true

mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev 2>/dev/null || true
mkdir -p /dev/pts /run /tmp /sysroot
mount -t devpts devpts /dev/pts 2>/dev/null || true
mount -t tmpfs tmpfs /run
mount -t tmpfs tmpfs /tmp

[ -c /dev/tty0 ] && exec >/dev/tty0 2>&1 </dev/tty0 || true

# Wake panel backlight immediately (kernel defaults to 78/255).
for bl in /sys/class/leds/lcd-backlight/brightness /sys/class/backlight/*/brightness; do
	[ -w "$bl" ] && printf '255' > "$bl" 2>/dev/null || true
done
[ -w /sys/class/graphics/fb0/blank ] && printf '0' > /sys/class/graphics/fb0/blank 2>/dev/null || true

log() {
	echo "[onyx-disk] $*" > /dev/kmsg 2>/dev/null || true
	echo "[onyx-disk] $*"
}

# Enable 1 GiB zram swap if available.
if [ -e /sys/block/zram0/disksize ]; then
	echo 1073741824 > /sys/block/zram0/disksize 2>/dev/null && \
		mkswap /dev/zram0 >/dev/null 2>&1 && \
		swapon /dev/zram0 2>/dev/null || true
fi

# Bring up configfs USB CDC-NCM gadget on usb0 (172.16.42.1/24) for host access.
modprobe libcomposite 2>/dev/null || true
modprobe usb_f_ncm 2>/dev/null || true
mount -t configfs none /sys/kernel/config 2>/dev/null || true
G=/sys/kernel/config/usb_gadget/g1
if [ -d /sys/kernel/config/usb_gadget ] && [ ! -d "$G" ]; then
	mkdir -p "$G" "$G/strings/0x409" "$G/configs/c.1/strings/0x409" "$G/functions/ncm.usb0" 2>/dev/null || true
	echo 0x18d1 > "$G/idVendor" 2>/dev/null || true
	echo 0xd001 > "$G/idProduct" 2>/dev/null || true
	echo "onyx-omarchy" > "$G/strings/0x409/serialnumber" 2>/dev/null || true
	echo "Amazon" > "$G/strings/0x409/manufacturer" 2>/dev/null || true
	echo "Fire HD 8 RAM Boot" > "$G/strings/0x409/product" 2>/dev/null || true
	echo "NCM" > "$G/configs/c.1/strings/0x409/configuration" 2>/dev/null || true
	ln -sf "$G/functions/ncm.usb0" "$G/configs/c.1/" 2>/dev/null || true
	UDC=$(ls /sys/class/udc 2>/dev/null | head -n 1)
	[ -n "$UDC" ] && echo "$UDC" > "$G/UDC" 2>/dev/null || true
fi
ip link set lo up 2>/dev/null || true
i=0
while [ $i -lt 20 ] && ! ip link show usb0 >/dev/null 2>&1; do
	sleep 0.1
	i=$((i + 1))
done
if ip link show usb0 >/dev/null 2>&1; then
	ip addr replace 172.16.42.1/24 dev usb0 2>/dev/null || true
	ip link set usb0 up 2>/dev/null || true
fi

# Wait for /dev/mmcblk0p19 (userdata) and mount as rootfs.
ROOTDEV="/dev/mmcblk0p19"
i=0
while [ $i -lt 50 ] && [ ! -b "$ROOTDEV" ]; do
	sleep 0.1
	i=$((i + 1))
done

if ! mount -t ext4 -o rw,noatime "$ROOTDEV" /sysroot; then
	log "Failed to mount $ROOTDEV; starting telnetd rescue on 172.16.42.1:23"
	/usr/bin/busybox-extras telnetd -p 23 -l /bin/sh 2>/dev/null || true
	while :; do /bin/sh -i || true; sleep 1; done
fi

log "Mounted $ROOTDEV -> switching root to /sbin/init (OpenRC)"
umount /dev/pts 2>/dev/null || true
mount --move /dev /sysroot/dev 2>/dev/null || true
mount --move /proc /sysroot/proc 2>/dev/null || true
mount --move /sys /sysroot/sys 2>/dev/null || true
mount --move /run /sysroot/run 2>/dev/null || true

exec switch_root /sysroot /sbin/init
/usr/bin/busybox-extras telnetd -p 23 -l /bin/sh 2>/dev/null || true
while :; do /bin/sh -i || true; sleep 1; done
