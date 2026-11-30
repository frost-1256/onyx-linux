#!/usr/bin/env python3
"""Build a preliminary TWRP-flashable postmarketOS installer for amazon-onyx.

Payload: boot-pmos.img (patched kernel, gzip initramfs, pmos_root= cmdline)
         rootfs-nofde.tar.gz (unencrypted pmOS edge rootfs)
Installer applies the on-device fixes we validated by hand:
  - /etc/fstab entry so stage-2 does not look for a pmOS_boot partition
  - root password hash (147147)
  - PermitRootLogin yes + our SSH public key
"""
import zipfile, os, hashlib

OUT = "/Users/shashwath/Documents/Amazon Fire 8 LineageOS/pmos-out"
ZIP = os.path.join(OUT, "pmos-amazon-onyx-phosh.zip")
BOOT = os.path.join(OUT, "boot-pmos5.img")
ROOTFS = os.path.join(OUT, "rootfs-phosh.tar.gz")

PW_HASH = "$6$pmos147$OevJIrZ7YEWfDOEZ/cdUwyHwFxGO8mqUhkX8GwSaCDplxdvkkxPJp4F8WLQp1aqGDbOBcmewa1V03BLwcJROD/"
PUBKEY = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIPfLA/H7UtG28K6RGOI+3qD5MuWFgkQ5GK2ETtIkoB+n onyx-pmos"

UPD = r"""#!/sbin/sh
# postmarketOS preliminary installer for Amazon Fire HD 8 (2020) / amazon-onyx
OUTFD=$2
ZIPFILE=$3
ui_print() { echo "ui_print $1"; echo "ui_print $1" >&OUTFD; }

ROOTDEV=/dev/block/platform/bootdevice/by-name/userdata
BOOTDEV=/dev/block/platform/bootdevice/by-name/boot

ui_print "postmarketOS installer (amazon-onyx, preliminary)"
ui_print "- kernel: pmOS 4.14.87, gzip initramfs, pmos_root on userdata"
ui_print "- rootfs: Nura edge, unencrypted, root password 147147"

umount /sdcard 2>/dev/null
umount /data 2>/dev/null
umount /mnt/pmroot 2>/dev/null

rm -rf /tmp/pmz; mkdir -p /tmp/pmz
ui_print "Extracting payload..."
unzip -o "$ZIPFILE" boot.img rootfs.tar.gz -d /tmp/pmz >/dev/null 2>&1
[ -f /tmp/pmz/boot.img ] || { ui_print "! boot.img missing from zip"; exit 1; }
[ -f /tmp/pmz/rootfs.tar.gz ] || { ui_print "! rootfs.tar.gz missing from zip"; exit 1; }

ui_print "Formatting root filesystem (userdata)..."
mkfs.ext4 -F -O ^metadata_csum,^huge_file -L pmOS_root "$ROOTDEV" >/dev/null 2>&1 \
	|| { ui_print "! mkfs.ext4 failed"; exit 1; }

mkdir -p /mnt/pmroot
mount -t ext4 "$ROOTDEV" /mnt/pmroot || { ui_print "! mount failed"; exit 1; }

ui_print "Installing rootfs (several minutes)..."
tar xzf /tmp/pmz/rootfs.tar.gz -C /mnt/pmroot 2>/tmp/pmz/tar.err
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

print("wrote", ZIP, os.path.getsize(ZIP), "bytes")
with zipfile.ZipFile(ZIP) as z:
    for i in z.infolist():
        print("  %-45s %10d" % (i.filename, i.file_size))
print("md5", hashlib.md5(open(ZIP, "rb").read()).hexdigest())
