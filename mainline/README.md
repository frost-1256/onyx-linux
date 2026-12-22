# Linux 6.18 and Phosh on the Fire HD 8 (2020)

A second port next to the 4.14 one in this repository: the MT8168 is a sibling
of the MT8365, which mainline Linux supports, so the tablet can run a recent
kernel with a real DRM/KMS display, Mesa (panfrost) and a Wayland shell.

It was made and tested on **one** tablet: 2 GiB, board `pvt1_1`, TAH/TG/BOE
panel. Other boards (3 GiB, other panels) need their own DTS changes.
**Flashing this can leave the tablet unable to boot, and it replaces Android.**
Unlocked bootloader required; back up the eMMC first.

## Status

| | |
|---|---|
| Display, backlight, touch, buttons, rotation | works |
| GPU | works, panfrost on Mali-G52 (OpenGL ES, Phosh/phoc) |
| Wi-Fi | works, with the vendor modules (see below) |
| Bluetooth | `hci0` comes up; pairing a device is not tested |
| Speaker, microphone, volume keys | works |
| Headphone jack | detected as a sound control; not tested with a plug |
| CPU frequency (850 to 2001 MHz), temperature limits | works, checked with `tools/cpustep.c` |
| Charging | works, 1.5 A from a PC's USB-C port; wall chargers not tested |
| USB-C as host (keyboards, sticks) | configured, not tested |
| Suspend, cameras | not tested / not working |

## Boot chain

stock LK -> U-Boot (`../uboot`, in the boot partition) -> `extlinux.conf` ->
Linux -> Alpine with OpenRC, greetd and Phosh.

LK only starts large images, so `uboot/wrap-lineage.py` puts U-Boot at the end
of a LineageOS kernel image. A second U-Boot in the recovery partition only
offers fastboot, as a way back in.

U-Boot shows a boot screen for two seconds and starts Linux. A volume key
pressed while it is shown opens the boot menu (previous kernel, SD card,
fastboot, restart, power off): volume keys move, power selects. Do not hold a
volume key at power-on, LK takes it: up is recovery, down is LK's own fastboot.
The screens are `uboot/board/ui.c`; `uboot/ui-preview.c` draws them on the PC.

## Building

Written for a NixOS host (`nix-shell` brings the compilers).

```
git clone --depth 1 -b onyx-lineage-24-20261218 \
	https://github.com/hanaretamae/android_kernel_amazon_mt8168 kernel   # 4e764795313e
cd kernel
for p in ../onyx-linux/mainline/patches/0*.patch; do git apply "$p"; done
nix-shell onyx/kernel-shell.nix --run "../onyx-linux/mainline/build.sh . ../kout"
ONYX_PASSWORD=... ../onyx-linux/mainline/mkrootfs.sh alpine-minirootfs.tar.gz ../kout rootfs.img
```

`patches/README.md` says what each patch is for. `mkrootfs.sh` makes a small
system with a console and SSH over USB (172.16.42.1); `setup-phosh`, run on the
tablet once it is online, installs the desktop.

Not automated yet, done by hand on the test tablet:

- moving the system from the SD image (`pmos_root`) to the eMMC (`userdata`);
- Wi-Fi and Bluetooth: the modules come from `onyx/build-conn.sh` in the kernel
  tree, `wmtboot` and `stpbt-bridge` from `../tools`, the services from
  `rootfs/`. The MT6631 **firmware is not included**; take it from your own
  tablet's vendor partition.

## Trying a new kernel or DTB safely

Copy it to `/boot` under another name, run `reboot-pmos` on the tablet (enters
the rescue U-Boot once), then on the PC:

```
mainline/tools/rescue-boot dtb.test "rootwait=20" Image.test
```

The default stays as it is, so a plain reboot goes back if the test fails.
A new U-Boot can be tried the same way, from RAM and without flashing:
`uboot/ramtest u-boot.bin`.

## Things that cost time

- `gpio-hog` nodes under `&pio` stop the boot: the MediaTek pin controller
  registers its GPIO chip before the pin ranges, the hog defers it for ever, and
  there is no eMMC and no USB. Use a pinctrl state.
- `CONFIG_TYPEC_TCPCI_MT6370` waits for a USB role switch, which MTU3 only has
  with `CONFIG_USB_MTU3_DUAL_ROLE`.
- Phosh's rotate button always goes to 270 degrees.
  `tools/phosh-landscape-90.py` patches it to 90; a phosh update undoes that.

## Credits

Kernel tree and the 3 GiB board's DTS: `hanaretamae/android_kernel_amazon_mt8168`.
The 4.14 port, `wmtboot` and the Wi-Fi bring-up: `sasobhabha/onyx-linux`.
