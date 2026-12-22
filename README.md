# onyx-linux — postmarketOS on the Amazon Fire HD 8 (2020, `amazon-onyx`)

postmarketOS port for the Amazon Fire HD 8 10th Gen (MT8168 + MT6631 consys).

There are two ports here:

- **[`mainline/`](mainline/README.md)**: Linux 6.18 with GPU acceleration and
  Phosh (Wayland), started by U-Boot ([`uboot/`](uboot)).
- `aports/`, `tools/`: Amazon's 4.14 kernel with X11 on the framebuffer. The
  rest of this file is about this one.

---

## Status

**Works**

- postmarketOS boots to X11; display, touch, buttons, USB gadget networking.
- Connectivity MCU boots, Wi-Fi firmware loads, `wlan0` is created and scans
  real access points (`nmcli device wifi list` lists nearby networks).
- `mtk-wifi` starts at boot and brings `wlan0` up without any manual steps.
- NetworkManager manages `wlan0`, gets a DHCP lease and DNS, and Wi-Fi becomes
  the default route (the USB default from `routewrangler` is dropped when
  `wlan0` comes up). Verified end to end against an iPhone hotspot
  (`172.20.10.0/28`, DNS `172.20.10.1`, HTTP fetch OK, connectivity `full`)
  and against a WPA2 AP (`192.168.4.26`).
- Applications run as the desktop user can open sockets: the Android
  paranoid-network groups are created and the user added to them.
- jwm desktop on X11: touch menu, `nmtui` for Wi-Fi, `mate-control-center`
  for settings, Firefox, Caja, on-screen keyboard.

**Known gaps**

- Bluetooth is wired up (`mtk-bt`, see below) but not yet verified on
  hardware. GPS and FM share the same MCU and are not wired up.
- No GPU/DRM driver: Xorg runs on `fbdev` (`/dev/fb0`), so there is no GL and
  no Wayland compositor. See the desktop section for what that rules out.
- The `bwrap` shim means flatpak apps started from a shell run unsandboxed;
  use `/usr/sbin/bwrap` explicitly if that matters.
- `wifi.cfg` / `txpowerctrl.cfg` are placeholders: the gen4m driver runs on its
  built-in defaults. The vendor image ships no such files for `mt8168_wlan.ko`,
  so no tuning data was available to copy.

## Desktop

Wayland/GNOME is not usable here. `mutter`/`gnome-shell` 51 dropped the X11
session, and this kernel exposes no `/dev/dri` node at all (MTK fbdev only), so
the Wayland native backend has no device to open. phosh, GNOME and other
Wayland shells cannot start; MATE runs on plain X11 instead.

MATE was tried as well: it installs and starts, but the desktop renders black
on the MTK fbdev/DDP path (the panel never shows), so the session is jwm, which
is known-good on this display.

`/root/.xinitrc` (started by the `xsession` OpenRC service) runs jwm, an xterm,
and `matchbox-keyboard` for the touchscreen. It also sets the panel backlight
to full: the kernel default is **78/255**, which on this panel is dim enough to
look like a dead screen, and that is what made the MATE session look "black"
once it started. `xset s off -dpms` keeps DPMS from blanking the fbdev panel,
and `fbdemo kick` forces a display commit after mode changes.

`/root/.jwmrc` adds a bottom tray with a **MENU** button (touch friendly) and
entries for Wi-Fi setup (`nmtui`), Network connections (`nm-connection-editor`),
Settings (`mate-control-center`), Firefox, Caja, a terminal and the keyboard.
`nm-applet` runs in the tray, and icons work via the `bwrap` shim (see below).

## GPU and Wayland

Not with this kernel. The GPU is a Mali-G52 (Bifrost). Amazon's 4.14 tree has
the Mali kbase driver r16p0, but the matching userspace is 32-bit Android only,
and the display is driven by MediaTek's own fbdev/DDP code, without DRM.

- **Mainline kernel**: the sibling SoC MT8365 is supported by mainline Linux,
  with panfrost and a DRM display driver. This is done: see
  [`mainline/`](mainline/README.md).
- **libhybris on LineageOS' 4.14.357 kernel** (kbase r25p0, 64-bit blobs) would
  need an Android container for the gralloc services. Not tried.
- **Software Wayland inside X11** (`WLR_BACKENDS=x11 WLR_RENDERER=pixman`, e.g.
  labwc or cage) should run here without a GPU. Not tried.

## Why Wi-Fi did not work before

Everything on the AP side was already correct — power domain, rails, EMI
reservation, pin control, chip id. Two userspace-side details were wrong, and
together they kept the MCU from ever booting:

1. **ROM patches were staged at the wrong EMI offsets.** The driver takes the
   EMI offset of each ROM patch from the `addRess` bytes supplied through
   `WMT_IOCTL_SET_ROM_PATCH_INFO`, not from the patch file header. The stock
   `wmt_launcher` reads the u32 at header offset `0x18`, keeps bytes 1..3 and
   zeroes byte 0; the kernel then computes
   `offset = (b2 << 16) | (b1 << 8) | b0`. For this firmware that is
   **BT = 0x80000, WiFi = 0x140000, MCU = 0x0**. Passing zeros stacked every
   patch at EMI+0, so the MCU booted the wrong image and never published the
   ROM signature `0x1D1E` at `0x18002600` (it read `0x4FD0` instead).
   `tools/wmtboot.c` now derives the bytes from each file header.

2. **The MCU firmware patch was never registered.** `mtk_wcn_soc_sw_init()`
   calls `wmt_ctrl_patch_search()`, which asks userspace over `/dev/stpwmt` for
   `srh_patch` and fails with `patch info perpare fail(-6)` when nobody answers.
   Registering the patch up front (`WMT_IOCTL_SET_PATCH_NUM` +
   `WMT_IOCTL_SET_PATCH_INFO`) makes the driver skip that handshake, so no
   userspace daemon is needed.

Two smaller things were needed after the MCU came up: the gen4m driver asks
`request_firmware()` for names the vendor image does not use, and a missing file
makes the loader fall back to the (absent) userspace helper and block for 60 s,
which times out the Wi-Fi power-on. `mtk-wifi` therefore creates:

| Name | Content |
| --- | --- |
| `wifi.cfg`, `txpowerctrl.cfg` | one comment line (driver defaults) |
| `WIFI_RAM_CODE_soc1_0_1a_1` | symlink to `WIFI_RAM_CODE_soc1_0_1a_1.bin` |
| `mtsoc1_0_patch_e1_hdr.bin` | copy of `soc1_0_patch_mcu_1a_1_hdr.bin` (the WiFi ROM patch) |

## Bluetooth: `stpbt-bridge` (untested on hardware)

The stock `bt_drv.ko` (FireOS vendor partition, 4.14.87, loads like the Wi-Fi
modules: every import is exported by `wmt_drv`) is MediaTek's
`stp_chrdev_bt.c`. It creates `/dev/stpbt`:

- `open()` calls `mtk_wcn_wmt_func_on(WMTDRV_TYPE_BT)` (WMT downloads the BT
  RAM patch) and fails with `EIO` until STP is ready;
- `write()` hands the buffer to `mtk_wcn_stp_send_data(..., BT_TASK_INDX)`;
- `read()` returns raw bytes from the STP BT queue;
- after a whole-chip reset `read()` returns `04 10 01 00` (HCI Hardware Error)
  and `write()` fails with `EIO`.

So the device carries an **H:4 byte stream** (packet type byte included),
which is what Android's `libbluetooth_mtk` uses as its H4 fd. There is no Linux
HCI driver for it, so `stpbt-bridge` creates a `/dev/vhci` controller and
copies packets both ways, re-framing the stpbt stream into whole H:4 packets
(vhci takes exactly one per `write()`). BlueZ then sees a normal `hci0`.

Pieces:

| Piece | What it does |
| --- | --- |
| kernel config | `CONFIG_BT`, BR/EDR + LE, RFCOMM/BNEP/HIDP, `CONFIG_BT_HCIVHCI` |
| `mtk-wifi` | touches `/run/mtk-connsys-ready` once `wmtboot init` is done |
| `mtk-bt` (OpenRC, supervise-daemon) | `insmod bt_drv.ko`, runs `stpbt-bridge -w /run/mtk-connsys-ready`, respawns after a chip reset |
| `bluetooth` | BlueZ `bluetoothd`, enabled in the default runlevel |

BD address: the bridge programs it with the MediaTek vendor command `0xFC1A`
from `/proc/idme/bt_mac_addr` (what FireOS' `btmac` reads), or from
`STPBT_BRIDGE_ARGS="-a XX:XX:XX:XX:XX:XX"` in `/etc/conf.d/mtk-bt`. Without
either the controller keeps its eFUSE address.

Bring-up check on the device (stop `mtk-bt` first):

```
stpbt-bridge -t          # HCI Reset / Read Local Version / Read BD_ADDR
rc-service mtk-bt start; bluetoothctl show
```

`CONFIG_ANDROID_PARANOID_NETWORK` does not restrict `AF_BLUETOOTH` here: the
check in `net/bluetooth/af_bluetooth.c` is behind `CONFIG_PARANOID_NETWORK`,
which does not exist in this tree.

## Userspace: `tools/wmtboot.c`

Static aarch64 helper that replaces Android's `wmt_loader` + `wmt_launcher`.

```
aarch64-linux-gnu-gcc -static -O2 -o wmtboot tools/wmtboot.c
```

Usage: `wmtboot init 0x23` (0x23 = BTIF full mode; also writes `"1"` to
`/dev/wmtWifi`), `wmtboot on`, `wmtboot names`, `wmtboot status`.

Ioctls used (decoded from the vendor module and cross-checked against the
disassembly of the stock `wmt_loader`/`wmt_launcher`):

| Device | Request | Meaning |
| --- | --- | --- |
| `/dev/wmtdetect` | `0x80047700` | `mtk_wcn_wmt_chipid_query()` |
| `/dev/wmtdetect` | `0x80047703` | `wmt_plat_get_soc_chipid()` |
| `/dev/wmtdetect` | `0x40047701` | `mtk_wcn_wmt_set_chipid(arg)` (must be `0x8168`) |
| `/dev/wmtdetect` | `0x80047705` | `sdio_detect_exit()` — release the sdio client |
| `/dev/wmtdetect` | `0x80047704` | `mtk_wcn_common_drv_init()` |
| `/dev/stpwmt` | `0xc008a015` | `WMT_IOCTL_WMT_CFG_NAME` (`char[NAME_MAX]`) |
| `/dev/stpwmt` | `0x4008a004` | `WMT_IOCTL_SET_PATCH_NAME` (`char*`) |
| `/dev/stpwmt` | `0x4004a00e` | `WMT_IOCTL_SET_PATCH_NUM` (`int`) |
| `/dev/stpwmt` | `0x4008a00f` | `WMT_IOCTL_SET_PATCH_INFO` (`struct wmt_patch_info`) |
| `/dev/stpwmt` | `0x4008a01f` | `WMT_IOCTL_SET_ROM_PATCH_INFO` (`struct wmt_rom_patch_info`) |
| `/dev/stpwmt` | `0x4004a005` | `WMT_IOCTL_SET_STP_MODE` (`int`) |
| `/dev/wmtWifi` | write `"1"` | power the Wi-Fi core on |

Note the two device nodes: the WMT ioctls live on `/dev/stpwmt` (created by
`common_drv_init`), while `/dev/wmtWifi` (from the chrdev/adaptor) only handles
power on/off. Sending the name ioctls to `/dev/wmtWifi` returns `ENOTTY`.

`wmtboot rd/wr <base> <offset> [value]` use `WMT_IOCTL_FDB_CTRL`; that ioctl is
compiled out of the shipped module (`#if WMT_DBG_SUPPORT`), so the commands
return 0 without touching registers.

## Kernel patches (in `aports/linux-amazon-onyx/APKBUILD`)

1. `arch/arm64/kernel/module.c` — force-enable ADRP relocations
   (`#if 1` instead of `#ifndef CONFIG_ARM64_ERRATUM_843419`). Without this the
   vendor modules fail with `unsupported RELA relocation: 275`.
2. Export `bcmp()` and add a stub `cfg80211_external_auth_request()`.
3. Enable `CONFIG_PINCTRL_MT8168`: its Kconfig prompt is gated on the undefined
   `ARCH_MT8168`, so consys power-on dereferenced a NULL pinctrl and panicked.
4. Ignore module symbol CRCs so vendor modules built for a nearby source drop
   load.

## Hardware / firmware notes

- SoC: MT8168, connectivity: MT6631 over consys (STP/BTIF, not SDIO). Both MMC
  controllers are `no-sdio`, so `hif_sdio_stp_on: no supported func probe` is
  expected.
- Firmware in `/lib/firmware`: `soc1_0_patch_mcu_1a_1_hdr.bin`,
  `soc1_0_ram_{mcu,bt,wifi}_1a_1_hdr.bin`, `WIFI_RAM_CODE_soc1_0_1a_1.bin`,
  `WMT_SOC.cfg`, copied from the stock vendor partition (`p18`).
- `/lib/modules/$(uname -r)/vendor` holds two module sets. Only the 4.14.87
  one (`wmt_drv`, `wmt_chrdev_wifi`, `wlan_drv_gen4m`) loads; the
  `mt8168_*.ko` files are vermagic `4.14.336+` and are not used.
- Stock init evidence: `wait /dev/wmtWifi`, `write /dev/wmtWifi "C"`,
  `wmt_launcher -p /vendor/firmware/ -o 1`, plus a one-shot `wmt_loader`.

## Repository layout

```
aports/linux-amazon-onyx/     kernel package (config + patches)
aports/device-amazon-onyx/    device package (init script, NM config, wmtboot)
tools/wmtboot.c               wmt_loader/wmt_launcher replacement
tools/stpbt-bridge.c          Bluetooth: /dev/stpbt <-> BlueZ (vhci)
mainline/                     Linux 6.18 + Phosh port: DTS, patches, rootfs, tools
uboot/                        U-Boot for onyx, started by the stock LK
build-x11-zip.py              builds the flashable pmOS zip
pack-boot.py                  boot image packing
```

## Why icons and GTK applets failed

gdk-pixbuf 2.44 ships no built-in image loaders: every icon and thumbnail is
decoded by a glycin loader running inside a bubblewrap sandbox. This Android
4.14 kernel has no `openat2()`, so bwrap fails immediately:

```
bwrap: Can't open source /usr: Function not implemented
```

Every image load then fails, and GTK aborts on its `image-missing` fallback
(`gtkiconhelper.c: ensure_surface_for_gicon: assertion failed`). That is what
killed `nm-applet`, `nm-connection-editor` and `marco`, and why the desktop had
no icons.

`/usr/local/bin/bwrap` (from `bwrap-shim`) discards the sandbox options and
executes the loader directly, keeping `--dbus-fd` and the environment. Icon
loading works; the loader just runs unsandboxed.

## Backlight and DPMS

The kernel starts the panel at **78/255**. On this panel that is dim enough to
look like a dead screen, which is why every session (including MATE) appeared
black. `/root/.xinitrc` sets it to 255 before starting jwm, and
`/etc/X11/xorg.conf.d/10-fbdev.conf` disables DPMS (`Option "DPMS" "false"`)
so the fbdev panel cannot be blanked.

Never restart the `xsession` service while X is running: the fbdev driver wedges
and leaves two Xorg processes in D state. Reboot instead.

## Why applications could not use the network

Three separate problems, on top of the firmware bring-up:

1. **Android paranoid networking.** The kernel is the Android 4.14 kernel with
   `CONFIG_ANDROID_PARANOID_NETWORK=y`. A non-root process may only create
   `AF_INET` sockets when it is in gid **3003** (`inet`; `net_raw` = 3004).
   The postmarketOS user database has no such groups, so every app run as
   `user` (uid 10000) failed with
   `socket(AF_INET,1,0): Permission denied` while root worked. The device
   package now installs `paranoid-net`, which creates the groups and adds local
   users to them at boot.
2. **Nothing to connect to.** NetworkManager managed `wlan0` but had no saved
   profile, and later a `routewrangler` default route via the USB gadget
   (`172.16.42.2`, metric 0) outranked the Wi-Fi default (metric 600), so even a
   connected Wi-Fi link was not used. `50-prefer-wifi` deletes the USB default
   when `wlan0` comes up.
3. **Icon loading is broken** (see known gaps), so `nm-applet` and
   `nm-connection-editor` abort. Wi-Fi is therefore configured with `nmtui`
   from the jwm menu, or with `nmcli`:

```
nmcli device wifi list
nmcli device wifi connect "SSID" password "PASSWORD"
```

Saved profiles use `connection.autoconnect yes`, so the tablet rejoins the
network on every boot.
