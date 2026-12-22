# onyx-linux — Linux (Omarchy A & postmarketOS) on the Amazon Fire HD 8 (2020, `amazon-onyx`)

Linux bringup for the Amazon Fire HD 8 / HD 8 Plus 10th Gen (`amazon-onyx`, MediaTek **MT8168** + **MT6631** CONNSYS, Android **4.14.87** kernel), supporting:

- **Omarchy A (`aarch64` Arch Linux ARM + OpenRC)** — on the `omarchy` branch (`omarchy-ram/`), with both **diskless RAM boot** (via `recovery`) and **standalone eMMC install** (`userdata` / `mmcblk0p19`). See [`omarchy-ram/README.md`](omarchy-ram/README.md) for full build and flashing instructions.
- **postmarketOS (`jwm` / X11)** — original Alpine/pmOS base (`aports/`).
- **Orchard Linux upstream RFC** — hardware descriptors (`chips/mt8168.toml`, `platforms/mt8168-onyx.toml`, `devices/amazon-onyx/device.toml`) and bringup docs submitted in [OrchardLinux/orchard#993](https://github.com/OrchardLinux/orchard/pull/993).

---

## Omarchy A (`omarchy` branch) Status

| Subsystem | Status | Notes |
| --- | --- | --- |
| Boot (eMMC Standalone) | Working | `boot-omarchy-disk.img` (`kernel-fix11`) on `boot` (`mmcblk0p14`), mounts `/dev/mmcblk0p19` (`25G` ext4), boots in ~15 s with ~2.5 GB free RAM |
| Boot (RAM / Recovery) | Working | `boot-omarchy-ram.img` on `recovery` (`mmcblk0p15`), USB CDC-NCM (`172.16.42.1`), streams rootfs over HTTP into `tmpfs` + `zram0` |
| Display (`800x1280`) | Working | MTK `fbdev` (`/dev/fb0`) → `Xorg` (`fbdev`) + `fbkick` (30 Hz `FBIOPAN_DISPLAY`) → `labwc` (`WLR_BACKENDS=x11`, `WLR_RENDERER=pixman`) + `wlr-randr 800x1280` |
| Touchscreen & Keys | Working | `goodix-ts` (`/dev/input/event3`) via `xf86-input-evdev` (`Mode "Absolute"`, `IgnoreRelativeAxes "true"`, `AutoAddDevices "false"`); keypad on `/dev/input/event1` |
| Desktop Shell & Apps | Working | Official `omarchy-a` + `omarchy-keyring`, `waybar` (Omarchy palette + touch controls), `fuzzel`, `swaybg` (Omarchy wallpaper), `foot`, `wvkbd-mobintl` toggleable OSK, Firefox |
| Lockscreen & Sleep | Working | `onyx-powerd` (`KEY_POWER`) toggles backlight `0`/`255` and launches fullscreen GTK3 `GtkLayerShell` (`LAYER_OVERLAY`) PIN lockscreen (`onyx-lock-ui`, SHA-256 hash in `/etc/onyx-lock.sha256`) |
| Auto-Rotation | Working | BMA255 accelerometer (`/sys/bus/platform/drivers/gsensor/sensordata`) polled by `onyx-autorotate` OpenRC service → `wlr-randr --output X11-1 --transform` |
| Wi-Fi (`wlan0`) | Working | MT6631 CONNSYS (`wmt_drv.ko`, `wmt_chrdev_wifi.ko`, patched `onyx_shim.ko`, `wlan_drv_gen4m.ko`, `wmtboot init 0x23`), `wpa_supplicant` + `udhcpc`, auto-connect on boot, non-root sockets via `paranoid-net` (`gid 3003`/`3004`) |
| USB Networking | Working | ConfigFS CDC-NCM (`usb0`, `172.16.42.1/24`), works natively on macOS and Linux |
| Package Management | Working | `pacman` with `DisableSandbox` (4.14 lacks Landlock) |
| Audio | Working | MT8168/MT6357 ALSA (`mt-snd-card`) + `onyx-audio` OpenRC service + static PipeWire sink/source (`10-onyx-alsa.conf`) + `pipewire-pulse` + `pipewire-alsa`; auto-switches speakers ↔ 3.5mm headphones via `ACCDET` |
| Bluetooth | Hardware OK (BlueZ needs `CONFIG_BT` kernel) | MT6631 `bt_drv.ko` + `/dev/stpbt` verified (`HCI Reset -> 040e0401030c00`); `onyx-bluetooth` + `onyx-bt-bridge` (`/dev/stpbt <-> /dev/vhci`) staged and `CONFIG_BT` / `CONFIG_BT_HCIVHCI=y` enabled in `config-amazon-onyx.aarch64` |
| Hardware Keys & Sensors | Working | `onyx-powerd` handles Power (sleep/wake/lock), Volume Up/Down (`wpctl`), 3.5mm headphone jack (`ACCDET`), and magnetic cover (`odm:hall_sensors`); `onyx-brightness` + Waybar `☀` / `VOL` controls |

> **Why OpenRC instead of `systemd`?** Arch Linux ARM's `systemd` / `systemd-udevd` (v262) requires syscalls absent in Android 4.14 (`openat2()`, `pidfd_open()`, Landlock). A side-by-side Alpine musl OpenRC (`0.55.1`) init runs at `/sbin/init` cleanly alongside Arch's glibc userspace. For the same reason, `quickshell` stalls on 4.14 (Qt 6.11 `QProcess` / missing `pidfd_open`), so native Wayland `waybar` + `fuzzel` provide the Omarchy shell.

---

## postmarketOS Base Status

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

- Bluetooth, GPS and FM share the same MCU but are not wired up yet
  (`mtk-wifi` only powers on the WIFI function).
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
omarchy-ram/                  Omarchy A (aarch64 + OpenRC) RAM-boot & eMMC port
  build-ram-boot.py           packs Android v1 boot-omarchy-ram.img (USB-NCM + zram)
  build-omarchy-ram-rootfs.sh builds trimmed RAM-boot rootfs tarball
  build-omarchy-disk.sh       builds full eMMC rootfs + boot-omarchy-disk.img
  stage-omarchy-openrc.py     offline OpenRC + fbdev/labwc + Wi-Fi overlay staging
  init-ram.sh / init-disk.sh  RAM-boot and eMMC initramfs scripts
  overlay/                    OpenRC services, Xorg config, lockscreen, autorotate, powerd
  dtbs/                       5 onyx hardware revision DTBs extracted from vmlinuz
  README.md                   detailed Omarchy A bringup & flashing guide
aports/linux-amazon-onyx/     kernel package (config + patches)
aports/device-amazon-onyx/    device package (init script, NM config, wmtboot)
tools/wmtboot.c               wmt_loader/wmt_launcher replacement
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
