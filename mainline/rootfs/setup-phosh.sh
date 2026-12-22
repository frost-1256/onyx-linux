#!/bin/sh
# Turn the base rootfs into a Phosh tablet. Run as root on the tablet with
# internet access; safe to run again.
set -eu
apk add eudev udev-init-scripts-openrc phosh phoc squeekboard greetd-phrog \
	phosh-mobile-settings gnome-console nautilus gnome-control-center \
	gnome-text-editor firefox mesa-dri-gallium mesa-egl mesa-gles mesa-utils \
	kmscube networkmanager networkmanager-wifi networkmanager-cli wpa_supplicant \
	bluez elogind polkit-elogind dbus font-noto font-noto-cjk font-noto-emoji \
	adwaita-icon-theme pipewire wireplumber pipewire-pulse pipewire-tools \
	pipewire-spa-bluez alsa-utils alsa-ucm-conf openrc-user-pam iio-sensor-proxy \
	openrc-settingsd udisks2 \
	upower xdg-user-dirs gsettings-desktop-schemas tzdata musl-locales grim

# pipewire: the group its realtime limits are for
for g in video render input audio netdev plugdev pipewire; do addgroup user "$g" 2>/dev/null || true; done

# libinput needs udev, not mdev
for s in mdev hwdrivers; do rc-update -q del "$s" sysinit 2>/dev/null || true; done
for s in udev udev-trigger udev-settle; do rc-update -q add "$s" sysinit; done
rc-update -q add udev-postmount default
for s in dbus elogind networkmanager bluetooth iio-sensor-proxy; do rc-update -q add "$s" default; done

# 90_onyx.gschema.override (the file is there before the schemas are)
glib-compile-schemas /usr/share/glib-2.0/schemas

# The sound server starts with the login (openrc-user-pam). Its mixer settings
# are the UCM profile /usr/share/alsa/ucm2/conf.d/amazon-onyx.
su user -c 'export HOME=/home/user; mkdir -p ~/.config/rc/runlevels/default
for s in pipewire wireplumber pipewire-pulse; do
	ln -sf /etc/user/init.d/$s ~/.config/rc/runlevels/default/$s
done'

# usb0 is the gadget (172.16.42.1), set up by local.d/usb-gadget.start
mkdir -p /etc/NetworkManager/conf.d
# Settings > About: device name and model (hostname1), disk size (udisks2). The
# Amazon partitions of the eMMC stay out of the file manager.
printf 'PRETTY_HOSTNAME="Fire HD 8"\nCHASSIS=tablet\nICON_NAME=computer-tablet\nHARDWARE_VENDOR="Amazon"\nHARDWARE_MODEL="Fire HD 8 (10th generation)"\n' > /etc/machine-info
printf 'SUBSYSTEM=="block", KERNEL=="mmcblk0*", ENV{DEVTYPE}=="partition", ENV{UDISKS_IGNORE}="1"\n' > /etc/udev/rules.d/90-onyx-udisks.rules
rc-update add openrc-settingsd default
printf '[keyfile]\nunmanaged-devices=interface-name:usb*\n' > /etc/NetworkManager/conf.d/50-usb-gadget.conf

ln -sf /usr/share/zoneinfo/Asia/Tokyo /etc/localtime
echo Asia/Tokyo > /etc/timezone

grep -q '^cfgfile=' /etc/conf.d/greetd 2>/dev/null &&
	sed -i 's|^cfgfile=.*|cfgfile="/etc/phrog/greetd-config.toml"|' /etc/conf.d/greetd ||
	echo 'cfgfile="/etc/phrog/greetd-config.toml"' >> /etc/conf.d/greetd
[ "${1:-}" = --no-greeter ] || rc-update -q add greetd default
