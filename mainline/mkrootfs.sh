#!/usr/bin/env bash
# Build the onyx pmOS-style rootfs image without root: an Alpine aarch64
# minirootfs, packages installed under proot + qemu-user, then an ext4 image
# (label pmos_root) made by mke2fs -d inside a user namespace.
# Usage: ONYX_PASSWORD=... mainline/mkrootfs.sh <minirootfs.tar.gz> <kernel out dir> <out.img>
# ONYX_PASSWORD becomes the password of "user" and root. sshd runs, so pick one.
# Needs: unshare (subuid map), proot, qemu-aarch64, mke2fs, img2simg.
set -euo pipefail
: "${ONYX_PASSWORD:?set the password for user and root}"
here=$(cd "$(dirname "$0")" && pwd)
tarball=$(realpath "$1"); kout=$(realpath "$2"); img=$(realpath -m "$3")
work=$(mktemp -d "${TMPDIR:-/tmp}/onyx-rootfs.XXXXXX")
# proot runs the dynamic Nix qemu-user inside the guest root, so /nix is
# bound in as well.
PATH="$(nix build --no-link --print-out-paths nixpkgs#qemu-user nixpkgs#proot \
	nixpkgs#e2fsprogs.bin | sed 's|$|/bin|' | paste -sd:):$PATH"
export here tarball kout img work PATH ONYX_PASSWORD
exec unshare --map-auto --map-root-user -- bash -euo pipefail -c '
R=$work/root
mkdir -p "$R"
tar -xzf "$tarball" -C "$R"
cp /etc/resolv.conf "$R/etc/resolv.conf"
run() { proot -q qemu-aarch64 -r "$R" -b /nix -b /dev -b /proc -b /sys -w / /usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin "$@"; }
run /sbin/apk update
run /sbin/apk add alpine-base busybox-extras openssh e2fsprogs e2fsprogs-extra doas util-linux-misc kbd zram-init
for s in devfs dmesg mdev hwdrivers; do run /sbin/rc-update add $s sysinit; done
for s in modules sysctl zram-init hostname bootmisc syslog networking; do run /sbin/rc-update add $s boot; done
for s in sshd local; do run /sbin/rc-update add $s default; done
for s in mount-ro killprocs savecache; do run /sbin/rc-update add $s shutdown; done
echo onyx > "$R/etc/hostname"
mkdir -p "$R/etc/network"; printf "auto lo\niface lo inet loopback\n" > "$R/etc/network/interfaces"
printf "127.0.0.1 localhost onyx\n" > "$R/etc/hosts"
printf "PARTLABEL=pmos_root / ext4 rw,relatime 0 1\n" > "$R/etc/fstab"
sed -i "s|^#*tty1::.*|tty1::respawn:/sbin/getty 38400 tty1|; s|^tty[2-6]::|#&|" "$R/etc/inittab"
install -m755 "$here/rootfs/usb-gadget.start" "$R/etc/local.d/usb-gadget.start"
install -m644 "$here/rootfs/udhcpd-usb0.conf" "$R/etc/udhcpd-usb0.conf"
install -Dm755 "$here/rootfs/reboot-pmos" "$R/usr/local/sbin/reboot-pmos"
install -Dm755 "$here/rootfs/setup-phosh.sh" "$R/usr/local/sbin/setup-phosh"
install -Dm644 "$here/rootfs/50-onyx-panic.conf" "$R/etc/sysctl.d/50-onyx-panic.conf"
install -Dm644 "$here/rootfs/60-onyx-memory.conf" "$R/etc/sysctl.d/60-onyx-memory.conf"
install -Dm644 "$here/rootfs/zram-init.confd" "$R/etc/conf.d/zram-init"
printf "# A crashed udevd would otherwise hold the boot for two minutes\nudev_settle_timeout=15\n" > "$R/etc/conf.d/udev-settle"
install -Dm755 "$here/rootfs/onyx-bootlog.initd" "$R/etc/init.d/onyx-bootlog"
install -Dm644 "$here/rootfs/90_onyx.gschema.override" "$R/usr/share/glib-2.0/schemas/90_onyx.gschema.override"
install -Dm755 "$here/rootfs/setup-vpud.sh" "$R/usr/local/sbin/setup-vpud"
install -Dm755 "$here/rootfs/run-vpud" "$R/usr/lib/vpud/run-vpud"
install -Dm755 "$here/rootfs/onyx-vpud.initd" "$R/etc/init.d/onyx-vpud"
mkdir -p "$R/etc/runlevels/boot"; ln -sf /etc/init.d/onyx-bootlog "$R/etc/runlevels/boot/onyx-bootlog"
mkdir -p "$R/usr/share/alsa/ucm2/conf.d"; cp -r "$here/ucm2/amazon-onyx" "$R/usr/share/alsa/ucm2/conf.d/"
run /usr/sbin/adduser -D -s /bin/ash user
run /usr/sbin/addgroup user wheel
printf "user:%s\nroot:%s\n" "$ONYX_PASSWORD" "$ONYX_PASSWORD" | run /usr/sbin/chpasswd
echo "permit persist :wheel" > "$R/etc/doas.d/wheel.conf"
mkdir -p "$R/boot/extlinux" "$R/lib/modules"
cp "$kout/arch/arm64/boot/Image" "$R/boot/Image"
cp "$kout/arch/arm64/boot/dts/mediatek/mt8168-amazon-onyx-2g.dtb" "$R/boot/"
cp -a "$kout/modinst/lib/modules/." "$R/lib/modules/"
cat > "$R/boot/extlinux/extlinux.conf" <<X
default onyx
timeout 1
label onyx
	kernel /boot/Image
	fdt /boot/mt8168-amazon-onyx-2g.dtb
	append console=tty0 root=PARTLABEL=pmos_root rootwait rw loglevel=7 thp_anon=64K:always net.ifnames=0 panic=10 oops=panic
X
rm -f "$R/etc/resolv.conf"
rm -f "$img" "$img.raw"
mke2fs -q -t ext4 -O ^metadata_csum,^orphan_file -L pmos_root -d "$R" "$img.raw" 6G
img2simg "$img.raw" "$img"
rm -f "$img.raw"
rm -rf "$work"
'
