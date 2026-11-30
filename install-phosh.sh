#!/bin/sh
# Install phosh on the running pmOS install from an offline apk bundle.
# Usage (on the device): sh install-phosh.sh /path/to/phosh-offline.tgz
set -e

BUNDLE="${1:-/tmp/phosh-offline.tgz}"
DIR=/var/tmp/phb

[ -f "$BUNDLE" ] || { echo "! bundle not found: $BUNDLE"; exit 1; }

echo "== network state (Wi-Fi should already work before installing a UI)"
ip -br link | grep -E "wlan|usb" || true

echo "== extracting $BUNDLE -> $DIR"
mkdir -p "$DIR"
tar xzf "$BUNDLE" -C "$DIR"

echo "== installing phosh (offline repo)"
apk add --allow-untrusted --repository "$DIR" \
	postmarketos-ui-phosh postmarketos-ui-phosh-openrc

echo "== enabling session services"
rc-update add dbus default 2>/dev/null || true
rc-update add seatd default 2>/dev/null || true
rc-update add greetd default 2>/dev/null || true

echo "== default user"
DEFAULT_USER=$(getent passwd 10000 | cut -d: -f1)
if [ -n "$DEFAULT_USER" ]; then
	echo "   found: $DEFAULT_USER"
	usermod -aG feedbackd "$DEFAULT_USER" 2>/dev/null || true
	usermod -aG video,audio,input,render "$DEFAULT_USER" 2>/dev/null || true
else
	echo "   ! no uid 10000 user; phosh autologin needs one"
fi

sync
echo "== done; reboot to start greetd/phosh"
