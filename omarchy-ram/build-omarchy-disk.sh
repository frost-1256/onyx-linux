#!/usr/bin/env bash
# Build the FULL (untrimmed) disk-installable aarch64 Omarchy A + OpenRC +
# Xorg-fbdev/evdev + labwc + MT6631 Wi-Fi firmware/modules rootfs tarball
# for /dev/mmcblk0p19 (userdata, 25.2 GiB) on Amazon Fire HD 8 (2020, onyx).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OMARCHY_TAR="${1:-/Users/shashwath/omarchy-a/out/releases/dev-20261205-191307/rootfs.tar.zst}"
VENDOR_DIR="${2:-/Users/shashwath/pmos-dsiprobe/wifiok-vendor}"
OUT_DIR="$REPO_ROOT/omarchy-ram"
OUT_TAR="$OUT_DIR/omarchy-disk-rootfs.tar.gz"

[ -f "$OMARCHY_TAR" ] || { echo "Missing Omarchy aarch64 rootfs: $OMARCHY_TAR" >&2; exit 1; }
[ -d "$VENDOR_DIR/modules" ] || { echo "Missing stock 4.14.87 vendor modules: $VENDOR_DIR/modules" >&2; exit 1; }

echo "==> Building FULL disk Omarchy A (aarch64) + OpenRC + Wi-Fi + Xorg-fbdev/evdev rootfs..."
docker run --rm -i --platform linux/arm64 \
  -v "$REPO_ROOT:/repo:ro" \
  -v "$OMARCHY_TAR:/inputs/omarchy.tar.zst:ro" \
  -v "$VENDOR_DIR:/inputs/vendor:ro" \
  -v "$OUT_DIR:/out" \
  alpine:3.21 /bin/sh -eux <<'INNER'
apk add --no-cache zstd tar gzip pigz python3 gcc musl-dev linux-headers

mkdir -p /work/root /work/openrc
echo "==> Extracting full aarch64 Omarchy A rootfs (keeping Firefox + fonts)..."
zstd -dc /inputs/omarchy.tar.zst | tar -xf - -C /work/root

echo "==> Installing xorg-server + xf86-video-fbdev + xf86-input-evdev + xset + xhost..."
cp /etc/resolv.conf /work/root/etc/resolv.conf
mkdir -p /work/root/proc /work/root/sys /work/root/dev
sed -e 's/^CheckSpace/#CheckSpace/' -e 's/^SigLevel.*/SigLevel = Never/' \
  /work/root/etc/pacman.conf > /work/root/tmp/pacman-nosig.conf
chroot /work/root /usr/bin/pacman --config /tmp/pacman-nosig.conf --disable-sandbox -Sy --noconfirm --needed \
  xorg-server xf86-video-fbdev xf86-input-evdev xorg-xset xorg-xhost
rm -f /work/root/tmp/pacman-nosig.conf

echo "==> Installing OpenRC + busybox-extras runtime (side-by-side musl)..."
apk --root /work/openrc --initdb --no-cache \
  --keys-dir /etc/apk/keys --repositories-file /etc/apk/repositories \
  add openrc busybox busybox-extras

mkdir -p /work/root/lib /work/root/sbin /work/root/bin /work/root/usr/libexec \
  /work/root/etc/init.d /work/root/etc/runlevels/sysinit \
  /work/root/etc/runlevels/boot /work/root/etc/runlevels/default

cp -a /work/openrc/lib/ld-musl-aarch64.so.1 /work/root/lib/
ln -sf ld-musl-aarch64.so.1 /work/root/lib/libc.musl-aarch64.so.1
for libdir in /work/openrc/lib /work/openrc/usr/lib; do
  for pat in librc.so libeinfo.so libcap.so; do
    for f in "$libdir"/${pat}*; do
      [ -e "$f" ] && cp -a "$f" /work/root/lib/ || true
    done
  done
done
[ -d /work/openrc/lib/rc ] && cp -a /work/openrc/lib/rc /work/root/lib/ || true
[ -d /work/openrc/usr/libexec/rc ] && cp -a /work/openrc/usr/libexec/rc /work/root/usr/libexec/ || true
for b in openrc openrc-run openrc-init openrc-shutdown rc-service rc-status rc-update start-stop-daemon supervise-daemon service; do
  [ -e "/work/openrc/sbin/$b" ] && cp -a "/work/openrc/sbin/$b" "/work/root/sbin/" || true
  [ -e "/work/openrc/usr/sbin/$b" ] && cp -a "/work/openrc/usr/sbin/$b" "/work/root/sbin/" || true
done
cp -a /work/openrc/bin/busybox /work/root/bin/busybox-openrc
if [ -e /work/openrc/bin/busybox-extras ]; then
  cp -a /work/openrc/bin/busybox-extras /work/root/bin/busybox-extras
else
  cp -a /work/openrc/usr/bin/busybox-extras /work/root/bin/busybox-extras
fi
cp -a /work/openrc/etc/rc.conf /work/root/etc/rc.conf
for s in devfs dmesg hwdrivers mdev procfs sysfs cgroups bootmisc hostname localmount fsck root modules networking urandom; do
  [ -e "/work/openrc/etc/init.d/$s" ] && cp -a "/work/openrc/etc/init.d/$s" "/work/root/etc/init.d/" || true
done
for s in devfs dmesg procfs sysfs; do
  [ -e "/work/root/etc/init.d/$s" ] && ln -sf "/etc/init.d/$s" "/work/root/etc/runlevels/sysinit/$s" || true
done
for s in root fsck localmount bootmisc modules; do
  [ -e "/work/root/etc/init.d/$s" ] && ln -sf "/etc/init.d/$s" "/work/root/etc/runlevels/boot/$s" || true
done
chroot /work/root /sbin/openrc --version

# OpenRC services: dbus, networkmanager, usb-shell, fbkick
cat > /work/root/etc/init.d/dbus <<'EOF'
#!/sbin/openrc-run
description="D-Bus system message bus"
command="/usr/bin/dbus-daemon"
command_args="--system --nofork --nopidfile"
command_background=true
pidfile="/run/dbus.pid"
depend() { need localmount; }
start_pre() {
  mkdir -p /run/dbus
  dbus-uuidgen --ensure 2>/dev/null || true
}
EOF
chmod 755 /work/root/etc/init.d/dbus
ln -sf /etc/init.d/dbus /work/root/etc/runlevels/default/dbus

cat > /work/root/etc/init.d/networkmanager <<'EOF'
#!/sbin/openrc-run
description="NetworkManager"
command="/usr/bin/NetworkManager"
command_args="--no-daemon"
command_background=true
pidfile="/run/NetworkManager.pid"
depend() { need dbus paranoid-net; after mtk-wifi usbnet; }
EOF
chmod 755 /work/root/etc/init.d/networkmanager
ln -sf /etc/init.d/networkmanager /work/root/etc/runlevels/default/networkmanager

cat > /work/root/etc/init.d/usb-shell <<'EOF'
#!/sbin/openrc-run
description="USB debug shell (telnetd on 172.16.42.1:23)"
command="/bin/busybox-extras"
command_args="telnetd -F -b 172.16.42.1 -p 23 -l /bin/sh"
command_background=true
pidfile="/run/usb-shell.pid"
depend() { need localmount; after usbnet; }
EOF
chmod 755 /work/root/etc/init.d/usb-shell
ln -sf /etc/init.d/usb-shell /work/root/etc/runlevels/default/usb-shell

cat > /work/fbkick.c <<'EOF'
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <unistd.h>
int main(void) {
    struct fb_var_screeninfo v;
    int fd = open("/dev/fb0", O_RDWR);
    if (fd < 0) return 1;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &v) < 0) return 1;
    for (;;) {
        v.activate = FB_ACTIVATE_NOW | FB_ACTIVATE_FORCE;
        ioctl(fd, FBIOPAN_DISPLAY, &v);
        usleep(33000);
    }
    return 0;
}
EOF
gcc -static -O2 -o /work/root/usr/local/bin/fbkick /work/fbkick.c
chmod 755 /work/root/usr/local/bin/fbkick

cat > /work/root/etc/init.d/fbkick <<'EOF'
#!/sbin/openrc-run
description="MTK fbdev panel commit loop (FBIOPAN_DISPLAY)"
command="/usr/local/bin/fbkick"
command_background=true
pidfile="/run/fbkick.pid"
depend() { need localmount; before omarchy-session; }
EOF
chmod 755 /work/root/etc/init.d/fbkick
ln -sf /etc/init.d/fbkick /work/root/etc/runlevels/default/fbkick

# Real binary /sbin/init (busybox-openrc)
rm -f /work/root/sbin/init
cp -a /work/openrc/bin/busybox /work/root/sbin/init
chmod 755 /work/root/sbin/init

# Compile static aarch64 wmtboot
gcc -static -O2 -Wall -o /work/wmtboot /repo/tools/wmtboot.c

# Bake stock 4.14.87 FireOS Wi-Fi/touch/audio firmware + kernel modules into rootfs
mkdir -p /work/root/lib/firmware /work/root/lib/modules/4.14.87/vendor
cp -a /inputs/vendor/firmware/* /work/root/lib/firmware/
cp -a /inputs/vendor/modules/*.ko /work/root/lib/modules/4.14.87/vendor/

# Apply onyx OpenRC + Xorg-fbdev/evdev/labwc + paranoid-net + mtk-wifi + bwrap-shim overlay
python3 /repo/omarchy-ram/stage-omarchy-openrc.py /work/root --wmtboot /work/wmtboot

# Disk fstab + set root & tablet passwords (override via OMARCHY_PASS env var)
printf '/dev/mmcblk0p19 / ext4 defaults,noatime 0 1\n' > /work/root/etc/fstab
OMARCHY_PASS="${OMARCHY_PASS:-changeme}"
chroot /work/root /bin/sh -c "echo \"root:$OMARCHY_PASS\" | chpasswd && echo \"tablet:$OMARCHY_PASS\" | chpasswd"

# Clean only pacman download cache
rm -rf /work/root/var/cache/pacman/pkg/*

echo "==> Full disk rootfs size:"
du -sh /work/root

echo "==> Packing /out/omarchy-disk-rootfs.tar.gz..."
tar --format=gnu -cf - -C /work/root . | pigz -4 > /out/omarchy-disk-rootfs.tar.gz.tmp
mv -f /out/omarchy-disk-rootfs.tar.gz.tmp /out/omarchy-disk-rootfs.tar.gz
ls -lh /out/omarchy-disk-rootfs.tar.gz
INNER
echo "==> Done: $OUT_TAR"
