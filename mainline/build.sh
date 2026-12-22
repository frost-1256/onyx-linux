#!/usr/bin/env bash
# Build the pmOS kernel for onyx (2 GiB) from a patched tree (see README.md).
# Run inside <tree>/onyx/kernel-shell.nix.
# Usage: mainline/build.sh <kernel tree> <output dir>
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
src=$(realpath "${1:?usage: $0 <kernel tree> <out>}")
out=$(realpath -m "${2:?usage: $0 <kernel tree> <out>}")
mkdir -p "$out"
dts=arch/arm64/boot/dts/mediatek
cp "$here/mt8168-amazon-onyx-2g.dts" "$src/$dts/"
grep -q onyx-2g "$src/$dts/Makefile" ||
	echo 'dtb-$(CONFIG_ARCH_MEDIATEK) += mt8168-amazon-onyx-2g.dtb' >> "$src/$dts/Makefile"
mk() { make -C "$src" O="$out" ARCH=arm64 CROSS_COMPILE="${CROSS_COMPILE:?}" LOCALVERSION= "$@"; }
mk defconfig
others=$(grep -E '^config ARCH_' "$src/arch/arm64/Kconfig.platforms" | awk '{print $2}' | grep -vx ARCH_MEDIATEK)
args=()
for a in $others; do args+=(--disable "$a"); done
"$src/scripts/config" --file "$out/.config" "${args[@]}"
"$src/scripts/kconfig/merge_config.sh" -m -O "$out" "$out/.config" "$here/onyx-pmos.config"
mk olddefconfig
while IFS= read -r line; do
	case "$line" in
	CONFIG_*=n) grep -qx "# ${line%=n} is not set" "$out/.config" || echo "WARN: $line not applied" ;;
	CONFIG_*) grep -qx "$line" "$out/.config" || echo "WARN: $line not applied" ;;
	esac
done < "$here/onyx-pmos.config"
mk -j"$(nproc)" Image modules mediatek/mt8168-amazon-onyx-2g.dtb
rm -rf "$out/modinst"
mk INSTALL_MOD_PATH="$out/modinst" INSTALL_MOD_STRIP=1 modules_install >/dev/null
ls -l "$out/arch/arm64/boot/Image" "$out/$dts/mt8168-amazon-onyx-2g.dtb"
