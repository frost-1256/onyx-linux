# onyx-linux — postmarketOS on the Amazon Fire HD 8 (2020, `amazon-onyx`)

postmarketOS port for the Amazon Fire HD 8 10th Gen (MT8168 + MT6631 consys).
The distribution boots, but **Wi-Fi does not work yet**. This README documents
exactly how far the bring-up got, so someone else can pick it up without
repeating the dead ends.

---

## HELP WANTED — the connectivity MCU never boots

**This is the one blocking problem.** Everything on the AP side is in place and
verified; the MediaTek connectivity MCU simply never comes alive.

> If you want to keep going, the only paths I see that could actually resolve it are:
> boot Fire OS once with a UART/serial capture to see what its kernel writes
> before the MCU answers, or get a working `dmesg` from a LineageOS boot on this
> same tablet and diff the consys register values at the same point. I can
> analyze either if you can capture it — I won't pretend I can crack the MCU
> handshake blind.

If you have **either** of these, please open an issue:

1. a UART/serial capture of a stock Fire OS or LineageOS boot on this tablet, or
2. a `dmesg` from a *working* Wi-Fi boot on this same hardware
   (`dmesg | grep -iE "consys|wmt|connsys"`), so the register values at the
   `consys_hw_reset_bit_set` polls can be compared.

Concrete data needed from a working boot:

- value of `mcu_base + 0x600` (0x18002600) right after reset deassert — we read `0x4fd0`, the ROM signature `0x1D1E` never appears
- value of `mcu_conn_hif_on_base + CPUPCR` (0x18007104) — we never see `0xB04`
- any consys register writes the working kernel performs that the module in this
  port does not (especially before the first STP packet)

---

## Status

**Works**

- postmarketOS 11 boots to X11; display, touch, buttons, USB gadget networking.
- Vendor kernel modules `mt8168_common.ko`, `mt8168_wlan_adaptor.ko`,
  `mt8168_wlan.ko` load and run (see "Kernel patches" below for what was needed).
- consys power-on completes: pin control, rails (`vcn18`, `vcn28`), CONN power
  domain, EMI reserved memory and CHIPID readback (`0x8168`) are all correct.
- `wmtboot` (userspace replacement for Android's `wmt_loader` + `wmt_launcher`)
  issues the complete ioctl sequence with every call returning 0.
- ROM patch files are found, parsed and DMA'd into EMI.

**Does not work**

- The connectivity MCU never responds, so `wlan0` is never created and
  `WIFI_write` ends in `WMT turn on WIFI fail!`.

## The failure, in full

After the patches are placed in EMI, the driver deasserts the MCU reset and polls
for the ROM signature:

```
[RomPatch]BTime=20240613154424,HVer=0x8a00,SVer=0x8a00,Platform=ALPS
[Rom Patch]Name=soc1_0_ram_bt_1a_1_hdr.bin,EmiOffset=0x0,Size=0x8b379
[Rom Patch]physAddr=0xbf000000, size=570233 virAddr=0x11100000
...
polling_consys_chipid:consys configuration id(0x1)
polling_consys_chipid:consys HW version id(0x8a00)
polling_consys_chipid:consys FW version id(0x8a00)
consys_hw_reset_bit_set:poll 0x1D1E(0): 0x18002600(0x4fd0), 0x1800216c(0x0), 0x18007104(0x0)
...
consys_hw_reset_bit_set:poll 0xB04(10): 0x18002600(0x4fd0), 0x1800216c(0x0), 0x18007104(0x271ae5ac)
wmt_dev_rx_timeout: gRxCount != 0
WIFI_write[E]: WMT turn on WIFI fail!
```

The AP-side MCU registers respond (they are in the always-on AP domain) but the
MCU core itself never executes: `0x18002600` stays `0x4fd0` instead of `0x1D1E`,
and `0x18007104` free-runs instead of settling at `0xB04`.

## What has already been ruled out

Do not spend time re-checking these — each was measured on hardware:

| Suspect | Result |
| --- | --- |
| Wrong chip family (Broadcom) | No. consys is MediaTek; DT has `mediatek,mt8168-consys`, 50 `wmt_*` symbols, zero `bcmdhd`. |
| SDIO transport | Impossible. Both MMC controllers are `no-sdio`; `hif_sdio_stp_on: no supported func probed` is expected. BTIF (`SET_STP_MODE` low nibble 3) is the correct transport. |
| SDIO client registration clash | Real (`-EBUSY`), fixed by `COMBO_IOCTL_MODULE_CLEANUP` before `common_drv_init`. Not the blocker. |
| Device tree | Our DTB and the LineageOS DTB are equivalent for consys (same regs, IRQs, no clocks, same pinctrl states). |
| Kernel config | Diffed against the recovered LineageOS config: identical except `CONFIG_CHECK_MTK8168_SRAM_STATUS`, whose source is not in any public tree. |
| Reserved memory / EMI | Correct: `consys-reserve-memory` is 4 MB `no-map`; driver reports `emi_size=4194304`, `emi_ap_phy_addr=0xbf000000`. |
| Power domain / rails | Correct: `conn on` in `pm_genpd_summary`; `vcn18`/`vcn28` enabled. |
| Pin control | Fixed (see patches); consys power-on no longer panics. |
| Patch file names | Fixed; the driver previously looked for the nonexistent default `mt66xx_patch_hdr.bin`. |

## Userspace: `tools/wmtboot.c`

Static aarch64 helper that replaces Android's `wmt_loader` + `wmt_launcher`.
Build:

```
aarch64-linux-gnu-gcc -static -O2 -o wmtboot tools/wmtboot.c
```

Deploy to `/root/wmtboot.bin` and run on a freshly booted device:

```
V=/lib/modules/4.14.87/vendor
insmod $V/mt8168_common.ko
insmod $V/mt8168_wlan_adaptor.ko
insmod $V/mt8168_wlan.ko
/root/wmtboot.bin init 0x23      # 0x23 = BTIF full mode
/root/wmtboot.bin on             # writes "1" to /dev/wmtWifi
ip link | grep wlan0
```

Ioctls used (decoded from the vendor module and cross-checked against the
disassembly of the stock `wmt_loader`/`wmt_launcher`):

| Device | Request | Meaning |
| --- | --- | --- |
| `/dev/wmtdetect` | `0x80047700` | `mtk_wcn_wmt_chipid_query()` |
| `/dev/wmtdetect` | `0x80047703` | `wmt_plat_get_soc_chipid()` |
| `/dev/wmtdetect` | `0x40047701` | `mtk_wcn_wmt_set_chipid(arg)` (must be `0x8168`, otherwise the COMBO path NULL-derefs) |
| `/dev/wmtdetect` | `0x80047705` | `sdio_detect_exit()` — release the sdio client |
| `/dev/wmtdetect` | `0x80047704` | `mtk_wcn_common_drv_init()` |
| `/dev/stpwmt` | `0xc008a015` | `WMT_IOCTL_WMT_CFG_NAME` (`char[NAME_MAX]`) |
| `/dev/stpwmt` | `0x4008a004` | `WMT_IOCTL_SET_PATCH_NAME` (`char*`) |
| `/dev/stpwmt` | `0x4008a01f` | `WMT_IOCTL_SET_ROM_PATCH_INFO` (`struct wmt_rom_patch_info`) |
| `/dev/stpwmt` | `0x4004a005` | `WMT_IOCTL_SET_STP_MODE` (`int`) |
| `/dev/wmtWifi` | write `"1"` | power the Wi-Fi core on |

Note the two device nodes: the WMT ioctls live on `/dev/stpwmt` (created by
`common_drv_init`), while `/dev/wmtWifi` (from `mt8168_wlan_adaptor`) only
handles power on/off. Sending the name ioctls to `/dev/wmtWifi` returns `ENOTTY`.

## Kernel patches (in `aports/linux-amazon-onyx/APKBUILD`)

1. `arch/arm64/kernel/module.c` — force-enable ADRP relocations
   (`#if 1` instead of `#ifndef CONFIG_ARM64_ERRATUM_843419`). Without this the
   vendor modules fail with `unsupported RELA relocation: 275`.
2. Export `bcmp()` and add a stub `cfg80211_external_auth_request()` — both were
   `Unknown symbol` for `mt8168_wlan.ko`.
3. Enable `CONFIG_PINCTRL_MT8168`: its Kconfig prompt is gated on the undefined
   `ARCH_MT8168`, so consys power-on dereferenced a NULL pinctrl and panicked.

## Hardware / firmware notes

- SoC: MT8168, connectivity: MT6631 over consys (STP/BTIF, not SDIO).
- Firmware in `/lib/firmware`: `soc1_0_patch_mcu_1a_1_hdr.bin`,
  `soc1_0_ram_{mcu,bt,wifi}_1a_1_hdr.bin`, `WIFI_RAM_CODE_soc1_0_1a_1.bin`,
  `WMT_SOC.cfg`.
- Vendor modules ship with vermagic `4.14.336+`; the relocation patch makes them
  load on our 4.14.87 kernel.
- Stock init evidence: `wait /dev/wmtWifi`, `write /dev/wmtWifi "C"`,
  `wmt_launcher -p /vendor/firmware/ -o 1`, plus a one-shot `wmt_loader`.

## Repository layout

```
aports/linux-amazon-onyx/     kernel package (config + patches)
aports/device-amazon-onyx/    device package (init scripts, NM config)
tools/wmtboot.c               wmt_loader/wmt_launcher replacement
build-x11-zip.py              builds the flashable pmOS zip
pack-boot.py                  boot image packing
```

## Contributing

If you can capture either of the logs described at the top of this file, that is
currently the single most useful contribution to this port.
