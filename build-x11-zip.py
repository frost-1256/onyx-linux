#!/usr/bin/env python3
"""Build the TWRP-flashable postmarketOS installer for amazon-onyx (X11/fbdev UI).

Payload: boot-pmos7.img (working kernel: panel init after DSI start, DSI debug
         dump, unconditional module-CRC accept)
         rootfs-x11.tar.gz (the running rootfs: Xorg fbdev + jwm + xterm +
         matchbox-keyboard + firefox-esr, touch via libinput/evdev, xsession
         and fbkick OpenRC services)
Installer fixes applied on top of the rootfs:
  - /etc/fstab entry so stage-2 does not look for a pmOS_boot partition
  - root password hash (147147) and SSH key
  - firmware + vendor kernel modules copied from the stock vendor partition
Differences from the earlier phosh zip: uses mke2fs (TWRP has no mkfs.ext4).
"""
import zipfile, os, hashlib

OUT = "/Users/shashwath/Documents/Amazon Fire 8 LineageOS/pmos-out"
ZIP = os.path.join(OUT, "pmos-amazon-onyx-x11.zip")
BOOT = os.path.join(OUT, "boot-pmos11.img")
WMTBOOT = "/Users/shashwath/pmos-dsiprobe/wmtboot"
ROOTFS = os.path.join(OUT, "rootfs-x11.tar.gz")

PW_HASH = "$6$pmos147$OevJIrZ7YEWfDOEZ/cdUwyHwFxGO8mqUhkX8GwSaCDplxdvkkxPJp4F8WLQp1aqGDbOBcmewa1V03BLwcJROD/"
PUBKEY = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIPfLA/H7UtG28K6RGOI+3qD5MuWFgkQ5GK2ETtIkoB+n onyx-pmos"

UPD = r"""#!/sbin/sh
# postmarketOS installer for Amazon Fire HD 8 (2020) / amazon-onyx
# X11 (fbdev) user interface, OpenRC, SSH over USB.
OUTFD=$2
ZIPFILE=$3
ui_print() { echo "ui_print $1"; echo "ui_print $1" >&OUTFD; }

ROOTDEV=/dev/block/platform/bootdevice/by-name/userdata
BOOTDEV=/dev/block/platform/bootdevice/by-name/boot

ui_print "postmarketOS installer (amazon-onyx)"
ui_print "- kernel: pmOS 4.14.87 + panel/DSI fixes, gzip initramfs"
ui_print "- rootfs: X11 fbdev desktop (jwm), touch + on-screen keyboard"
ui_print "- root password 147147, SSH root@172.16.42.1 over USB"
ui_print "- internet over USB (host must NAT 172.16.42.0/24)"

umount /sdcard 2>/dev/null
umount /data 2>/dev/null
umount /mnt/pmroot 2>/dev/null

rm -rf /tmp/pmz; mkdir -p /tmp/pmz
ui_print "Extracting boot image..."
unzip -p "$ZIPFILE" boot.img > /tmp/pmz/boot.img 2>/dev/null
[ -s /tmp/pmz/boot.img ] || { ui_print "! boot.img missing from zip"; exit 1; }

ui_print "Formatting root filesystem (userdata)..."
# TWRP ships mke2fs, not mkfs.ext4
if command -v mke2fs >/dev/null 2>&1; then
	mke2fs -F -t ext4 -O ^metadata_csum,^huge_file -L pmOS_root "$ROOTDEV" >/dev/null 2>&1
else
	mkfs.ext4 -F -O ^metadata_csum,^huge_file -L pmOS_root "$ROOTDEV" >/dev/null 2>&1
fi || { ui_print "! formatting userdata failed"; exit 1; }

mkdir -p /mnt/pmroot
mount -t ext4 "$ROOTDEV" /mnt/pmroot || { ui_print "! mount failed"; exit 1; }

# stream from the zip: the payload does not fit in TWRP's tmpfs twice
ui_print "Installing rootfs (several minutes)..."
unzip -p "$ZIPFILE" rootfs.tar.gz 2>/dev/null | tar xzf - -C /mnt/pmroot 2>/tmp/pmz/tar.err
if [ $? -ne 0 ]; then
	ui_print "! tar failed:"
	tail -3 /tmp/pmz/tar.err | while read -r l; do ui_print "$l"; done
	umount /mnt/pmroot
	exit 1
fi

ui_print "Applying device fixes..."
printf '/dev/mmcblk0p19 / ext4 defaults,noatime 0 1\n' > /mnt/pmroot/etc/fstab
sed -i 's|^root:[^:]*:|root:PWHASH:|' /mnt/pmroot/etc/shadow
grep -q '^PermitRootLogin' /mnt/pmroot/etc/ssh/sshd_config 2>/dev/null \
	|| echo 'PermitRootLogin yes' >> /mnt/pmroot/etc/ssh/sshd_config
mkdir -p /mnt/pmroot/root/.ssh
printf '%s\n' 'PUBKEY' > /mnt/pmroot/root/.ssh/authorized_keys
chmod 700 /mnt/pmroot/root/.ssh
chmod 600 /mnt/pmroot/root/.ssh/authorized_keys

# USB networking: keep the host-NAT default route and DNS across reboots
cat > /mnt/pmroot/etc/init.d/usbnet <<'EOS'
#!/sbin/openrc-run
description="Internet over the USB link (NAT on the host)"
depend() { need localmount; after unudhcpd.usb0 network; }
start() {
	ebegin "Configuring USB upstream route and DNS"
	ip route replace default via 172.16.42.2 dev usb0 mtu 1300 2>/dev/null
	printf "nameserver 1.1.1.1\nnameserver 9.9.9.9\n" > /etc/resolv.conf
	eend $?
}
stop() {
	ebegin "Removing USB upstream route"
	ip route del default via 172.16.42.2 dev usb0 2>/dev/null
	eend 0
}
EOS
chmod +x /mnt/pmroot/etc/init.d/usbnet
mkdir -p /mnt/pmroot/etc/runlevels/default
ln -sf /etc/init.d/usbnet /mnt/pmroot/etc/runlevels/default/usbnet
printf 'nameserver 1.1.1.1\nnameserver 9.9.9.9\n' > /mnt/pmroot/etc/resolv.conf

# MediaTek MT6631 (CONNSYS) Wi-Fi: load the stock vendor modules, power the
# core on through /dev/wmtWifi and wait for wlan0 to register with cfg80211.
cat > /mnt/pmroot/etc/init.d/mtk-wifi <<'EOS'
#!/sbin/openrc-run
description="MediaTek MT6631 (CONNSYS) Wi-Fi bring-up"
depend() {
	need localmount
	after bootmisc modules
	before net networkmanager wpa_supplicant
}
devnode() {
	[ -e "$1" ] && return 0
	major=$(awk -v n="$2" '$2 == n { print $1 }' /proc/devices 2>/dev/null)
	[ -n "$major" ] && mknod "$1" c "$major" 0
	return 0
}
start() {
	ebegin "Loading MediaTek connectivity modules"
	rev=$(uname -r)
	v=/lib/modules/$rev/vendor
	insmod "$v/mt8168_common.ko" 2>/dev/null || modprobe mt8168_common 2>/dev/null
	if [ -x /usr/local/bin/wmtboot ]; then
		# detect the chip, set the SoC chip id and bring the WMT core up
		/usr/local/bin/wmtboot init >/dev/null 2>&1
		insmod "$v/mt8168_wlan_adaptor.ko" 2>/dev/null
		insmod "$v/mt8168_wlan.ko" 2>/dev/null
		sleep 1
		/usr/local/bin/wmtboot on >/dev/null 2>&1
	else
		insmod "$v/mt8168_wlan_adaptor.ko" 2>/dev/null
		insmod "$v/mt8168_wlan.ko" 2>/dev/null
	fi
	eend 0

	devnode /dev/stpwmt stpwmt
	devnode /dev/wmtWifi wmtWifi

	if [ -e /dev/wmtWifi ]; then
		ebegin "Powering on the Wi-Fi core"
		printf 1 > /dev/wmtWifi
		eend $?
	else
		eerror "no /dev/wmtWifi: connectivity modules did not register"
	fi

	i=0
	while [ $i -lt 40 ] && [ ! -e /sys/class/net/wlan0 ]; do
		sleep 0.5
		i=$((i + 1))
	done
	[ -e /sys/class/net/wlan0 ] && einfo "wlan0 registered" || eerror "wlan0 did not appear"
	return 0
}
stop() {
	ebegin "Powering off the Wi-Fi core"
	printf 0 > /dev/wmtWifi 2>/dev/null
	eend 0
}
EOS
chmod +x /mnt/pmroot/etc/init.d/mtk-wifi
ln -sf /etc/init.d/mtk-wifi /mnt/pmroot/etc/runlevels/default/mtk-wifi
unzip -p "$ZIPFILE" wmtboot > /mnt/pmroot/usr/local/bin/wmtboot 2>/dev/null
chmod +x /mnt/pmroot/usr/local/bin/wmtboot
mkdir -p /mnt/pmroot/etc/NetworkManager/conf.d
cat > /mnt/pmroot/etc/NetworkManager/conf.d/00-mtk-wifi.conf <<'EOS'
# MediaTek gen4m rejects NL80211_CMD_SET_MAC during scans; keep the MAC stable.
[device]
wifi.scan-rand-mac-address=no

[connection]
wifi.cloned-mac-address=permanent
EOS

# Wi-Fi + touch firmware and vendor modules live on the stock vendor partition (p18)
VENDORDEV=/dev/block/platform/bootdevice/by-name/vendor
mkdir -p /mnt/pmvendor
if mount -t ext4 -o ro "$VENDORDEV" /mnt/pmvendor 2>/dev/null; then
	ui_print "Copying firmware from vendor partition..."
	for f in WIFI_RAM_CODE_soc1_0_1a_1.bin soc1_0_ram_wifi_1a_1_hdr.bin \
	         soc1_0_ram_mcu_1a_1_hdr.bin soc1_0_patch_mcu_1a_1_hdr.bin \
	         soc1_0_ram_bt_1a_1_hdr.bin WMT_SOC.cfg goodix_firmware.bin; do
		[ -f "/mnt/pmvendor/firmware/$f" ] && cp "/mnt/pmvendor/firmware/$f" /mnt/pmroot/lib/firmware/
	done
	mkdir -p /mnt/pmroot/lib/modules/4.14.87/vendor
	cp /mnt/pmvendor/lib/modules/mt8168_*.ko /mnt/pmroot/lib/modules/4.14.87/vendor/ 2>/dev/null
	umount /mnt/pmvendor
else
	ui_print "! vendor partition not mountable - skipping firmware copy"
fi

sync
umount /mnt/pmroot

ui_print "Flashing boot image..."
dd if=/tmp/pmz/boot.img of="$BOOTDEV" bs=2048 2>/dev/null || { ui_print "! dd failed"; exit 1; }
sync

ui_print "Done. Reboot to system."
ui_print "Desktop: X11 fbdev, jwm, xterm, on-screen keyboard"
ui_print "SSH over USB: root@172.16.42.1 (password 147147)"
exit 0
"""

UPD = UPD.replace("PWHASH", PW_HASH).replace("PUBKEY", PUBKEY)


def zi(name, mode):
    z = zipfile.ZipInfo(name)
    z.compress_type = zipfile.ZIP_STORED
    z.external_attr = mode << 16
    return z


with zipfile.ZipFile(ZIP, "w", zipfile.ZIP_STORED, allowZip64=True) as z:
    z.writestr(zi("META-INF/com/google/android/update-binary", 0o100755), UPD)
    z.writestr(zi("META-INF/com/google/android/updater-script", 0o100644), b"# shell-script zip\n")
    z.write(BOOT, "boot.img")
    z.write(ROOTFS, "rootfs.tar.gz")
    z.write(WMTBOOT, "wmtboot")

print("wrote", ZIP, os.path.getsize(ZIP), "bytes")
with zipfile.ZipFile(ZIP) as z:
    for i in z.infolist():
        print("  %-45s %10d" % (i.filename, i.file_size))
print("md5", hashlib.md5(open(ZIP, "rb").read()).hexdigest())
