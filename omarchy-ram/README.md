# Omarchy A (`aarch64`) on Amazon Fire HD 8 / HD 8 Plus (2020, `amazon-onyx`)

Bringup of **Omarchy A** (Arch Linux ARM `aarch64`, `labwc` Wayland compositor) on the
MediaTek **MT8168 + MT6631** Fire HD 8 (10th Gen, `amazon-onyx`) running the downstream
Android **4.14.87** kernel with **OpenRC** — supporting both **diskless RAM boot**
(via `recovery` + USB CDC-NCM) and **standalone eMMC install** (`userdata`, `mmcblk0p19`).

---

## Hardware & Bringup Status

| Subsystem | Status | Notes |
| --- | --- | --- |
| Boot (RAM / Recovery) | Working | `boot-omarchy-ram.img` on `recovery` (`mmcblk0p15`), USB CDC-NCM (`172.16.42.1`), streams rootfs over HTTP into `tmpfs` + `zram0` |
| Boot (eMMC Standalone) | Working | `boot-omarchy-disk.img` on `boot` (`mmcblk0p14`) using `kernel-fix11`, mounts `/dev/mmcblk0p19` (`25G` ext4) |
| Display (`800x1280`) | Working | MTK `fbdev` (`/dev/fb0`) → `Xorg` (`fbdev`) + `fbkick` (`FBIOPAN_DISPLAY` 30 Hz) → `labwc` (`WLR_BACKENDS=x11`, `WLR_RENDERER=pixman`) + `wlr-randr 800x1280` |
| Touchscreen & Buttons | Working | `goodix-ts` (`/dev/input/event3`) via `xf86-input-evdev` with `Mode "Absolute"` + `IgnoreRelativeAxes "true"`; keypad on `/dev/input/event1` |
| Desktop Shell & Apps | Working | `labwc`, `waybar` + `fuzzel` + `swaybg` (Omarchy Tokyo Night wallpaper & touch menu), `foot`, `wvkbd-mobintl` on-screen keyboard, Firefox |
| Screen Lock & Sleep | Working | `onyx-powerd` listens for `KEY_POWER` (`/dev/input/event1`), toggles backlight `0`/`255`, and locks with a fullscreen GTK3 `GtkLayerShell` (`LAYER_OVERLAY`) touch PIN pad (`onyx-lock-ui`, SHA-256 PIN in `/etc/onyx-lock.sha256`) |
| Auto-Rotation | Working | BMA255 accelerometer (`/sys/bus/platform/drivers/gsensor/sensordata`) polled by `onyx-autorotate` OpenRC service → `wlr-randr --output X11-1 --transform` |
| Wi-Fi (`wlan0`) | Working | MT6631 CONNSYS via `wmt_drv.ko`, `wmt_chrdev_wifi.ko`, patched `onyx_shim.ko`, `wlan_drv_gen4m.ko`, `wmtboot init 0x23`, `wpa_supplicant` + `udhcpc` + auto-connect on boot |
| USB Networking | Working | ConfigFS CDC-NCM (`usb0`, `172.16.42.1/24`), native on macOS and Linux |
| Battery & Charging | Working | `/sys/class/power_supply/battery` (`status`, `capacity`) |
| Audio | Working | MT8168/MT6357 ALSA (`mt-snd-card`) + `onyx-audio` OpenRC service + static PipeWire sink/source (`10-onyx-alsa.conf`), `pipewire-pulse`, `pipewire-alsa`, auto speaker ↔ 3.5mm headphone switching (`ACCDET`), hardware volume keys |
| Bluetooth | Hardware OK (BlueZ needs `CONFIG_BT` kernel) | MT6631 `bt_drv.ko` + `/dev/stpbt` verified (`HCI Reset -> 040e0401030c00`); `onyx-bluetooth` + `onyx-bt-bridge` (`/dev/stpbt <-> /dev/vhci`) installed and `CONFIG_BT` / `CONFIG_BT_HCIVHCI=y` enabled in `config-amazon-onyx.aarch64` |
| Brightness & Cover | Working | `onyx-brightness` + Waybar `☀` control; `onyx-powerd` watches `odm:hall_sensors` (`SW_LID`) for magnetic cover sleep/wake |
| `pacman` | Working | Requires `DisableSandbox` in `/etc/pacman.conf` (4.14 has no Landlock) + `pacman-key --init` / `--populate archlinuxarm archlinux` |

---

## Compatibility Gaps Solved (4.14.87 Kernel vs. Modern Arch ARM / Omarchy A)

1. **No `/dev/dri` (DRM/KMS) — Wayland `labwc` on MTK `fbdev`**
   * `wlroots 0.20` (`labwc`) cannot open `/dev/fb0` directly.
   * Solution: [10-fbdev.conf](overlay/etc/X11/xorg.conf.d/10-fbdev.conf) runs `Xorg` on `/dev/fb0` (DPMS disabled) alongside a static `fbkick` daemon (`FBIOPAN_DISPLAY` at 30 Hz so MT8168 commits framebuffer updates to the DSI panel). [onyx-omarchy-session](overlay/usr/local/libexec/onyx-omarchy-session) launches `labwc -m` inside `Xorg :0` using `WLR_BACKENDS=x11`, `WLR_RENDERER=pixman`, `WLR_NO_HARDWARE_CURSORS=1`, and auto-resizes the X11 output from `1024x768` to native `800x1280` via `wlr-randr`.

2. **OpenRC instead of `systemd` (and 4.14 syscall gaps)**
   * Arch Linux ARM's `systemd` and `systemd-udevd` (v262) fail on kernel `4.14.87` due to missing syscalls (`openat2()`, `pidfd_open()`, Landlock) and `# CONFIG_FHANDLE is not set`.
   * Solution:
     * Side-by-side Alpine `aarch64` musl OpenRC (`0.55.1`) + `busybox-openrc` installed at `/sbin/init` (with `/lib/libc.musl-aarch64.so.1 -> ld-musl-aarch64.so.1`, zero conflict with Arch's glibc).
     * Touch input uses `xf86-input-evdev` with static `InputDevice` entries and `AutoAddDevices "false"` (no `udevd` needed).
     * `bwrap-shim` in `/usr/local/bin/bwrap` matches both `/usr/libexec/glycin-loaders/*` (Alpine) and `/usr/lib/glycin-loaders/*` (Arch Linux ARM), fixing `swaybg` wallpapers and GTK image loading without `openat2()`.
     * `DisableSandbox` in `/etc/pacman.conf` disables Landlock sandboxing in `pacman`.
     * Quickshell (`qs`) loads `shell.qml` but stalls in `pipe_wait` with `<defunct>` helper children on 4.14 (Qt 6.11 `QProcess`/missing `pidfd_open`); native Wayland `waybar` + `fuzzel` styled in Omarchy's palette (`#101315` / `#142620` / `#8bcbb1`) provide the top bar and touch launcher.
     * [config-amazon-onyx.aarch64](../aports/linux-amazon-onyx/config-amazon-onyx.aarch64) has been updated with `CONFIG_FHANDLE=y`, built-in USB ConfigFS, `CONFIG_OVERLAY_FS=y`, `CONFIG_SQUASHFS=y`, `CONFIG_NFS_FS=y`/`CONFIG_NFS_V4=y`, and `# CONFIG_ANDROID_PARANOID_NETWORK is not set` for future kernel builds.

3. **Android Paranoid Networking (`gid 3003` / `3004`)**
   * Stock 4.14 Android kernels reject `AF_INET` sockets from non-root processes unless the user belongs to gid `3003` (`inet`) / `3004` (`net_raw`).
   * Solution: [paranoid-net.initd](../aports/device-amazon-onyx/paranoid-net.initd) and [stage-omarchy-openrc.py](stage-omarchy-openrc.py) create `inet:3003` / `net_raw:3004` and enroll `tablet`, `dbus`, `networkmanager`, and all regular users (`1000..59999`), enabling full non-root networking.

4. **MT6631 Wi-Fi (`wlan0`) without `udevd`**
   * Must boot with `kernel-fix11` (which enables `CONFIG_PINCTRL_MT8168` to prevent CONSYS NULL pinctrl panics) and stock 4.14.87 FireOS modules/firmware (`wmt_drv.ko`, `wmt_chrdev_wifi.ko`, `wlan_drv_gen4m.ko`, `WIFI_RAM_CODE_soc1_0_1a_1.bin`, `soc1_0_*`, `WMT_SOC.cfg`).
   * `onyx_shim.ko` provides the missing `log_timer_to_vitals_v2` symbol (with its duplicate `cfg80211_external_auth_request` export removed when running on `kernel-fix11`, which already exports it).
   * Because `NetworkManager` marks `wlan0` unmanaged without `udevd`, `/usr/local/bin/wifi-connect` uses `wpa_supplicant` + `busybox-openrc udhcpc` directly:
     ```sh
     sudo wifi-connect "<YOUR_SSID>" "<YOUR_PASSWORD>"
     ```

---

## Repository Files

* [build-ram-boot.py](build-ram-boot.py) & [init-ram.sh](init-ram.sh) — packs Android v1 `boot-omarchy-ram.img` (USB CDC-NCM + 2 GiB `zram0` + `tmpfs` HTTP/SD/NFS RAM boot).
* [build-omarchy-ram-rootfs.sh](build-omarchy-ram-rootfs.sh) — builds a trimmed (~2.1 GB expanded / ~836 MB `.tar.gz`) RAM-bootable `aarch64` Omarchy A + OpenRC tarball in Docker (`linux/arm64`).
* [build-omarchy-disk.sh](build-omarchy-disk.sh) & [init-disk.sh](init-disk.sh) — builds the full untrimmed eMMC rootfs (`3.2 GB` expanded) and standalone `boot-omarchy-disk.img` for `/dev/mmcblk0p19`.
* [stage-omarchy-openrc.py](stage-omarchy-openrc.py) — offline overlay staging script (OpenRC services, `10-fbdev.conf`, `onyx-omarchy-session`, `bwrap-shim`, `mtk-wifi`, `paranoid-net`).
* [dtbs/](dtbs/) — all 5 hardware revision DTBs (`proto`, `hvt`, `evt`, `dvt`, `pvt1_1`) extracted from `vmlinuz`.

---

## Quick Usage

### 1. Diskless RAM Boot (via `recovery` partition — zero writes to `userdata`)
Amazon's LK bootloader disables `fastboot boot`, so flash the RAM-boot image to `recovery` (`mmcblk0p15`):
```sh
python3 omarchy-ram/build-ram-boot.py
./omarchy-ram/build-omarchy-ram-rootfs.sh /path/to/omarchy-a-aarch64-rootfs.tar.zst
python3 -m http.server 8080 --bind 0.0.0.0 --directory omarchy-ram &

fastboot flash recovery omarchy-ram/boot-omarchy-ram.img
fastboot oem reboot-recovery
```
Assign `172.16.42.2/24` on the host's `Fire HD 8 RAM Boot` USB-NCM interface; the tablet pulls `omarchy-rootfs.tar.gz` into RAM and boots OpenRC automatically.

### 2. Standalone eMMC Install (`mmcblk0p19` + `boot`)
```sh
OMARCHY_PASS="<YOUR_PASSWORD>" ./omarchy-ram/build-omarchy-disk.sh \
  /path/to/omarchy-a-aarch64-rootfs.tar.zst \
  /path/to/stock-4.14.87-vendor
```
From the RAM-boot debug shell (`172.16.42.1:23`), format `/dev/mmcblk0p19` (`ext4 -O ^metadata_csum,^huge_file`), stream `omarchy-disk-rootfs.tar.gz` into it, and `dd` `boot-omarchy-disk.img` (built with `kernel-fix11`) onto `/dev/mmcblk0p14` (`boot`).

---

## Notes & Troubleshooting

* **Heavy browsers**: Software rasterization (`--disable-gpu-compositing`) on quad-core Cortex-A53 can peg CPU at 100% under Chromium/Chrome and temporarily starve `labwc`/`fbkick`. Prefer Firefox or lightweight apps.
* **Never restart `Xorg` live**: On MTK `fbdev`, restarting `Xorg` while running can wedge the framebuffer driver in `D` state; reboot instead.
* **Orchard Linux descriptors**: Corresponding `platforms/mt8168-onyx.toml`, `chips/mt8168.toml`, and `devices/amazon-onyx/device.toml` descriptors were submitted upstream in [OrchardLinux/orchard#993](https://github.com/OrchardLinux/orchard/pull/993).
