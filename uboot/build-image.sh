#!/usr/bin/env bash
# Build U-Boot for onyx and wrap it as a boot/recovery image for the stock LK.
# BOOTCMD in the environment replaces the default boot command (for a rescue
# image: BOOTCMD="onyxmenu fastboot").
# Usage: uboot/build-image.sh <u-boot tree> <lineage Image> <pvt1_1 dtb> <ramdisk> <out.img>
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
u=$(realpath "$1"); kernel=$(realpath "$2"); dtb=$(realpath "$3"); rd=$(realpath "$4"); out=$(realpath -m "$5")
"$here/prepare.sh" "$u"
nix-shell "$here/shell.nix" --run "set -e; cd '$u'; make -s O=out onyx_defconfig; if [ -n \"\${BOOTCMD:-}\" ]; then scripts/config --file out/.config --set-str BOOTCOMMAND \"\$BOOTCMD\"; fi; make -s O=out LOCALVERSION= -j$(nproc)"
tmp=$(mktemp); tramp=$(mktemp -d); trap 'rm -rf "$tmp" "$tramp"' EXIT
nix-shell "$here/shell.nix" --run "set -e; \${CROSS_COMPILE}as -o '$tramp/t.o' '$here/fbtest/tramp.S'; \${CROSS_COMPILE}objcopy -O binary -j .text '$tramp/t.o' '$tramp/tramp.bin'"
"$here/wrap-lineage.py" "$kernel" "$tramp/tramp.bin" "$u/out/u-boot.bin" "$tmp"
"$here/mkbootimg-onyx.py" "$tmp" "$dtb" "$out" "bootopt=64S3,32N2,64N2" "$rd"
