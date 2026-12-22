#!/bin/sh
# Install MediaTek's video codec daemon for the MT8365 (Genio 350), which the
# MT8168's hardware decoders and encoder need. Run as root on the tablet with
# internet access; safe to run again.
#
# The daemon is proprietary (MediaTek's AIoT software licence, in
# /usr/lib/vpud/LICENSE) and not part of this repository: it is fetched from
# MediaTek's own, and the C library it wants from Debian.
set -eu
rev=0aa300089f5f80dc4a21b17cfb7690eac82aead8
vpud=https://gitlab.com/mediatek/aiot/rity/vpud/-/raw/$rev
glibc=libc6_2.41-12+deb13u5_arm64.deb
d=/usr/lib/vpud
w=$(mktemp -d); trap 'rm -rf "$w"; apk del -q .vpud-setup 2>/dev/null || true' EXIT
apk add -q setpriv
apk add -q --virtual .vpud-setup dpkg

get() { # get <name> <sha256> <url>...
	n=$1; s=$2; shift 2
	for u; do
		wget -q -O "$w/$n" "$u" && echo "$s  $w/$n" | sha256sum -c -s && return 0
	done
	echo "$n: not found, or not the expected file" >&2; exit 1
}
get vpud ec8e375193db0f700bfcc1194a074aac55065349d197e21883d6a9a25c6934f8 "$vpud/mt8365/aarch64/vpud"
get libvpud_vcodec.so da6979b2d8a83cd8900e6556eb146ec68eaa273e69e8930e066de633a54ddb53 "$vpud/mt8365/aarch64/libvpud_vcodec.so"
get LICENSE ea0e05cbfdefb35a07259e499626d60c5cfbf119ac57200fd3e8ccf502cfc8bc "$vpud/LICENSE"
get libc6.deb 0966fc3da1a26cc57647c68b5736f791b6e7eb498173a7993f63b6c89b4ed4f5 \
	"https://deb.debian.org/debian/pool/main/g/glibc/$glibc" \
	"https://snapshot.debian.org/file/0211eeeed5b5ca90c8c47ed06e22e557a82795d2"
dpkg-deb -x "$w/libc6.deb" "$w/deb"

addgroup -S vpud 2>/dev/null || true
adduser -S -D -H -h /dev/null -s /sbin/nologin -G vpud vpud 2>/dev/null || true
mkdir -p "$d"
install -m755 "$w/vpud" "$w/libvpud_vcodec.so" "$d/"
install -m644 "$w/LICENSE" "$d/"
for f in ld-linux-aarch64.so.1 libc.so.6 libm.so.6; do
	install -m755 "$(find "$w/deb" -name "$f" | head -n1)" "$d/"
done
printf 'mediatek,mt8168\0' > "$d/compatible"
rc-update -q add onyx-vpud default
echo "The codec daemon is in $d. Start it with: rc-service onyx-vpud start"
