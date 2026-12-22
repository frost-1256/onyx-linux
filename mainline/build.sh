#!/usr/bin/env bash
# Build the pmOS kernel for onyx (2 GiB) from a patched tree (see README.md).
# Run inside <tree>/onyx/kernel-shell.nix.
# Usage: mainline/build.sh <kernel tree> <output dir> [config]
# "config" stops after writing the configuration. GENERIC=1 leaves the tuning
# for this tablet's CPU and memory out (onyx-tuned.config).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
src=$(realpath "${1:?usage: $0 <kernel tree> <out>}")
out=$(realpath -m "${2:?usage: $0 <kernel tree> <out>}")
mkdir -p "$out"
dts=arch/arm64/boot/dts/mediatek
cp "$here/mt8168-amazon-onyx-2g.dts" "$src/$dts/"
grep -q onyx-2g "$src/$dts/Makefile" ||
	echo 'dtb-$(CONFIG_ARCH_MEDIATEK) += mt8168-amazon-onyx-2g.dtb' >> "$src/$dts/Makefile"
flags=; frags=("$here/onyx-pmos.config")
[ -n "${GENERIC:-}" ] || { flags=-mtune=cortex-a53; frags+=("$here/onyx-tuned.config"); }
mk() { make -C "$src" O="$out" ARCH=arm64 CROSS_COMPILE="${CROSS_COMPILE:?}" LOCALVERSION= KCFLAGS="$flags" "$@"; }
mk defconfig
others=$(grep -E '^config ARCH_' "$src/arch/arm64/Kconfig.platforms" | awk '{print $2}' | grep -vx ARCH_MEDIATEK)
args=()
for a in $others; do args+=(--disable "$a"); done
"$src/scripts/config" --file "$out/.config" "${args[@]}"
"$src/scripts/kconfig/merge_config.sh" -m -O "$out" "$out/.config" "$here/onyx-pmos.config"
mk olddefconfig
if [ -z "${GENERIC:-}" ]; then
	# Errata, clocks, pin controllers, regulators and network cards that this
	# tablet does not have. The A53's own errata stay.
	args=()
	for o in $(grep -oE '^CONFIG_((ARM64|AMPERE|CAVIUM|FUJITSU|HISILICON|QCOM|NVIDIA|RENESAS|ROCKCHIP|NXP|SOCIONEXT)_[A-Z0-9_]*ERRATUM[A-Z0-9_]*|PINCTRL_MT[0-9]+|COMMON_CLK_MT[0-9A-Z_]+|REGULATOR_[A-Z0-9_]+|NET_VENDOR_[A-Z0-9_]+)=[ym]' "$out/.config" |
		sed 's/^CONFIG_//; s/=.*//' | grep -vE 'MT8365|MT6357|MT6370|ERRATUM_(843419|845719|826319|827319|824069|819472)$|REGULATOR_(FIXED_VOLTAGE|GPIO|PWM)$'); do
		args+=(--disable "$o")
	done
	"$src/scripts/config" --file "$out/.config" "${args[@]}"
	"$src/scripts/kconfig/merge_config.sh" -m -O "$out" "$out/.config" "$here/onyx-tuned.config"
	mk olddefconfig
fi
cat "${frags[@]}" | while IFS= read -r line; do
	# The last fragment that names an option decides
	o=${line%%=*}
	[[ $line = CONFIG_* && $line = "$(cat "${frags[@]}" | grep "^$o=" | tail -1)" ]] || continue
	case "$line" in
	*=n) ! grep -q "^$o=" "$out/.config" || echo "WARN: $line not applied" ;;
	*) grep -qxF "$line" "$out/.config" || echo "WARN: $line not applied" ;;
	esac
done
[ "${3:-}" != config ] || exit 0
mk -j"$(nproc)" Image modules mediatek/mt8168-amazon-onyx-2g.dtb
rm -rf "$out/modinst"
mk INSTALL_MOD_PATH="$out/modinst" INSTALL_MOD_STRIP=1 modules_install >/dev/null
ls -l "$out/arch/arm64/boot/Image" "$out/$dts/mt8168-amazon-onyx-2g.dtb"
