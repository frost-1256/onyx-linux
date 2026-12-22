#!/usr/bin/env bash
# Build a RAM-bootable aarch64 Omarchy A + OpenRC + Xorg-fbdev/labwc rootfs
# tarball for Amazon Fire HD 8 (2020, onyx) inside a native linux/arm64 container.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OMARCHY_TAR="${1:-/Users/shashwath/omarchy-a/out/releases/dev-20261205-191307/rootfs.tar.zst}"
OUT_DIR="$REPO_ROOT/omarchy-ram"
OUT_TAR="$OUT_DIR/omarchy-rootfs.tar.gz"

[ -f "$OMARCHY_TAR" ] || { echo "Missing Omarchy aarch64 rootfs: $OMARCHY_TAR" >&2; exit 1; }

echo "==> Building RAM-sized Omarchy A (aarch64) + OpenRC + Xorg-fbdev rootfs in Docker (arm64)..."
docker run --rm -i --platform linux/arm64 \
  -v "$REPO_ROOT:/repo:ro" \
  -v "$OMARCHY_TAR:/inputs/omarchy.tar.zst:ro" \
  -v "$OUT_DIR:/out" \
  alpine:3.21 /bin/sh -eux <<'INNER'
apk add --no-cache zstd tar gzip pigz python3 gcc musl-dev linux-headers

mkdir -p /work/root /work/openrc
echo "==> Extracting aarch64 Omarchy A rootfs..."
zstd -dc /inputs/omarchy.tar.zst | tar -xf - -C /work/root

echo "==> Installing xorg-server + xf86-video-fbdev + xset + xhost inside Omarchy A..."
cp /etc/resolv.conf /work/root/etc/resolv.conf
mkdir -p /work/root/proc /work/root/sys /work/root/dev
sed -e 's/^CheckSpace/#CheckSpace/' -e 's/^SigLevel.*/SigLevel = Never/' \
  /work/root/etc/pacman.conf > /work/root/tmp/pacman-nosig.conf
chroot /work/root /usr/bin/pacman --config /tmp/pacman-nosig.conf --disable-sandbox -Sy --noconfirm --needed \
  xorg-server xf86-video-fbdev xf86-input-evdev xorg-xset xorg-xhost
rm -f /work/root/tmp/pacman-nosig.conf
test -x /work/root/usr/bin/Xorg
test -f /work/root/usr/lib/xorg/modules/drivers/fbdev_drv.so

echo "==> Installing clean aarch64 OpenRC runtime (side-by-side musl, zero glibc conflict)..."
apk --root /work/openrc --initdb --no-cache \
  --keys-dir /etc/apk/keys --repositories-file /etc/apk/repositories \
  add openrc busybox busybox-extras

mkdir -p /work/root/lib /work/root/sbin /work/root/bin \
  /work/root/etc/init.d /work/root/etc/runlevels/sysinit \
  /work/root/etc/runlevels/boot /work/root/etc/runlevels/default

# Copy musl loader + OpenRC shared libs & runtime without touching Arch glibc
mkdir -p /work/root/usr/libexec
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
# Verify OpenRC executes cleanly inside the Arch ARM rootfs
chroot /work/root /sbin/openrc --version

# Minimal OpenRC dbus system bus service (uses Arch dbus-daemon)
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

# USB debug shell (telnetd on 172.16.42.1:23) so we can inspect logs/services live
cat > /work/root/etc/init.d/usb-shell <<'EOF'
#!/sbin/openrc-run
description="USB RAM-boot debug shell (telnetd on 172.16.42.1:23)"
command="/bin/busybox-extras"
command_args="telnetd -F -b 172.16.42.1 -p 23 -l /bin/sh"
command_background=true
pidfile="/run/usb-shell.pid"
depend() { need localmount; after usbnet; }
EOF
chmod 755 /work/root/etc/init.d/usb-shell
ln -sf /etc/init.d/usb-shell /work/root/etc/runlevels/default/usb-shell

# MTK fbdev panel refresh daemon: calls FBIOPAN_DISPLAY so MT8168 commits /dev/fb0 frames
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
        usleep(33000); /* ~30 Hz panel commit */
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

# Install busybox-openrc as a REAL binary at /sbin/init (not an absolute symlink,
# so initramfs `[ -x /sysroot/sbin/init ]` succeeds before switch_root!)
rm -f /work/root/sbin/init
cp -a /work/openrc/bin/busybox /work/root/sbin/init
chmod 755 /work/root/sbin/init
test -f /work/root/sbin/init && test -x /work/root/sbin/init
test -x /work/root/sbin/openrc
test -x /work/root/sbin/openrc-run

echo "==> Compiling static aarch64 wmtboot..."
gcc -static -O2 -Wall -o /work/wmtboot /repo/tools/wmtboot.c

echo "==> Applying onyx OpenRC + Xorg-fbdev/labwc + paranoid-net overlay..."
python3 /repo/omarchy-ram/stage-omarchy-openrc.py /work/root --wmtboot /work/wmtboot

echo "==> Trimming dev/build bloat, unused Apple GPU drivers, CJK fonts, and Firefox so rootfs fits cleanly in RAM..."
rm -rf /work/root/var/cache/pacman/pkg/* \
       /work/root/usr/share/doc/* \
       /work/root/usr/share/man/* \
       /work/root/usr/share/info/* \
       /work/root/usr/share/gtk-doc/* \
       /work/root/usr/share/gir-1.0/* \
       /work/root/usr/include/* \
       /work/root/usr/lib/cmake/* \
       /work/root/usr/lib/firefox \
       /work/root/usr/lib/libvulkan_powervr_mesa.so \
       /work/root/usr/lib/libvulkan_asahi.so \
       /work/root/usr/lib/modules/* \
       /work/root/usr/lib/firmware/* \
       /work/root/boot/*
# Drop static archive (.a) dev libraries (not used at runtime)
find /work/root/usr/lib -name '*.a' -delete 2>/dev/null || true
# Drop huge CJK/regional Noto fonts (keeps Latin/UI/Nerd/Omarchy fonts)
find /work/root/usr/share/fonts -type f \( -iname '*CJK*' -o -iname '*NotoSerif*' -o -iname '*NotoSans[A-Z][a-z]*' \) ! -iname '*NotoSans-Regular*' ! -iname '*NotoSans-Bold*' ! -iname '*NotoSansMono*' -delete 2>/dev/null || true
if [ -d /work/root/usr/share/locale ]; then
  find /work/root/usr/share/locale -mindepth 1 -maxdepth 1 ! -name "en*" ! -name "locale.alias" -exec rm -rf {} +
fi

echo "==> Final expanded rootfs size (and top dirs):"
du -sh /work/root
du -sh /work/root/usr/* 2>/dev/null | sort -hr | head -n 10

echo "==> Packing /out/omarchy-rootfs.tar.gz (GNU tar format for BusyBox compatibility, parallel pigz)..."
tar --format=gnu -cf - -C /work/root . | pigz -4 > /out/omarchy-rootfs.tar.gz.tmp
mv -f /out/omarchy-rootfs.tar.gz.tmp /out/omarchy-rootfs.tar.gz
ls -lh /out/omarchy-rootfs.tar.gz
INNER
echo "==> Done: $OUT_TAR"
