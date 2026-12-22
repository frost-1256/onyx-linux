#!/bin/sh
# Copy the onyx board files into a mainline U-Boot tree.
# Usage: uboot/prepare.sh <u-boot source dir>
set -eu
here=$(cd "$(dirname "$0")" && pwd)
u=${1:?usage: $0 <u-boot source dir>}
cp "$here/mt8168-amazon-onyx-2g.dts" "$u/dts/upstream/src/arm64/mediatek/"
cp "$here/onyx_defconfig" "$u/configs/"
mkdir -p "$u/board/mediatek/onyx"
cp "$here/onyx.env" "$u/board/mediatek/onyx/onyx.env"
cp "$here"/board/* "$u/board/mediatek/onyx/"
# LK loads the boot image "kernel" at 0x40080000 like an old arm64 Image
# (text_offset 0x80000): give U-Boot a Linux Image header.
grep -q "amazon-onyx" "$u/arch/arm/mach-mediatek/Kconfig" || cat >> "$u/arch/arm/mach-mediatek/Kconfig" <<'K'

# amazon-onyx: started by the stock LK as an arm64 Linux Image
config MTK_LK_PAYLOAD
	bool "Start U-Boot from the MediaTek LK as a Linux Image (amazon-onyx)"
	depends on ARM64
	select LINUX_KERNEL_IMAGE_HEADER

config LNX_KRNL_IMG_TEXT_OFFSET_BASE
	default 0x40000000 if MTK_LK_PAYLOAD
K
# The name that "fastboot devices" shows next to the serial number
sed -i 's/fastboot_name\[\] = "Android Fastboot"/fastboot_name[] = "U-Boot Fastboot"/' \
	"$u/drivers/usb/gadget/f_fastboot.c"
grep -q '"U-Boot Fastboot"' "$u/drivers/usb/gadget/f_fastboot.c"
