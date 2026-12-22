# Linux 7.4 and Phosh on the Fire HD 8 (2020)

A second port next to the 4.14 one in this repository: the MT8168 is a sibling
of the MT8365, which mainline Linux supports, so the tablet can run a recent
kernel with a real DRM/KMS display, Mesa (panfrost) and a Wayland shell.

The version for Linux 6.18 is in the branch `mainline-6.18`.

It was made and tested on **one** tablet: 2 GiB, board `pvt1_1`, TAH/TG/BOE
panel. Other boards (3 GiB, other panels) need their own DTS changes.
**Flashing this can leave the tablet unable to boot, and it replaces Android.**
Unlocked bootloader required; back up the eMMC first.

## Status

| | |
|---|---|
| Display, backlight, touch, buttons, rotation | works |
| GPU | works, panfrost on Mali-G52 (OpenGL ES, Phosh/phoc) |
| Wi-Fi | works, with the vendor modules (see below). Joining a network can take 30 to 50 s or fail: for some seconds after joining, the tablet misses much of what is sent to it. Same with 6.18; cause not known |
| Bluetooth | `hci0` comes up; pairing a device is not tested |
| Speaker, microphone, volume keys | sound card present on 7.4; listened to on 6.18 only |
| Headphone jack | detected as a sound control; not tested with a plug |
| Accelerometer (mCube MC3416) | works; automatic rotation is off until switched on in the quick settings |
| Light and proximity sensor (LTR-559) | works |
| Cameras (two GC2375H) | both deliver 30 frames/s, checked with the sensors' test pattern; not yet with a camera app |
| Video codecs | H.264, HEVC, VP8, VP9, MPEG-2/4 decoders and H.264 encoder, for GStreamer programs only (see below) |
| CPU frequency (850 to 2001 MHz), temperature limits | works, checked with `tools/cpustep.c` |
| Charging | works, 1.5 A from a PC's USB-C port; wall chargers not tested |
| Suspend | works (`deep`), wakes by the power button or the clock; after 15 minutes without use on battery |
| USB-C as host (keyboards, sticks) | configured, not tested |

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
	https://github.com/hanaretamae/android_kernel_amazon_mt8168 onyx-6.18   # 4e764795313e
tar -xf linux-7.4.tar.xz		# from kernel.org
cp -a onyx-6.18/onyx linux-7.4/		# vendor Wi-Fi/Bluetooth modules, build shell
cd linux-7.4
for p in ../onyx-linux/mainline/patches-7.4/0*.patch; do git apply "$p"; done
nix-shell onyx/kernel-shell.nix --run "../onyx-linux/mainline/build.sh . ../kout"
nix-shell onyx/kernel-shell.nix --run "onyx/build-conn.sh ../kout ../conn"
ONYX_PASSWORD=... ../onyx-linux/mainline/mkrootfs.sh alpine-minirootfs.tar.gz ../kout rootfs.img
```

`patches-7.4/README.md` says what the patches are for. `mkrootfs.sh` makes a small
system with a console and SSH over USB (172.16.42.1); `setup-phosh`, run on the
tablet once it is online, installs the desktop.

Not automated yet, done by hand on the test tablet:

- moving the system from the SD image (`pmos_root`) to the eMMC (`userdata`);
- Wi-Fi and Bluetooth: the modules come from `onyx/build-conn.sh` in the kernel
  tree, `wmtboot` and `stpbt-bridge` from `../tools`, the services from
  `rootfs/`. The MT6631 **firmware is not included**; take it from your own
  tablet's vendor partition.

## Video codecs and Mesa

The hardware codecs need MediaTek's daemon `vpud`, which is proprietary and not
in this repository. `setup-vpud`, run on the tablet, fetches it from MediaTek's
GitLab; it then runs as its own user, without network and without privileges.

The decoders give frames in a tiled format (MM21). Mesa up to at least 26.3.2
uses up all memory when it shows them, so `onyx-vpud` does not start without a
fixed `libgallium` in `/usr/local/lib`. `mesa/` has the patch and a cross build
of that one library (about 2.5 minutes on a laptop); `mesa/build` expects an
Alpine aarch64 tree with Mesa's build dependencies in `../root`, `mesa/enter`
runs commands in it. `mesa/gst-gtk4-tiled-stride.patch` is for the GTK4 video
sink of gst-plugins-rs. Firefox and mpv (ffmpeg) cannot use MM21 and decode in
software.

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
- Do not read `/sys/kernel/debug/regulator/regulator_summary` on 7.4: it locks up
  the regulator core.
- The bootloader's picture is still being read from memory when the display
  driver starts. Gating the OVL's clock during a read stopped the display for
  good in one boot of eight; clearing `OVL_EN` does not end the frame.
- Only the power button and the clock end `deep` sleep: set an RTC alarm before
  suspending over SSH.
- Phosh's rotate button always goes to 270 degrees.
  `tools/phosh-landscape-90.py` patches it to 90; a phosh update undoes that.

## Credits

Kernel tree and the 3 GiB board's DTS: `hanaretamae/android_kernel_amazon_mt8168`.
The 4.14 port, `wmtboot` and the Wi-Fi bring-up: `sasobhabha/onyx-linux`.
