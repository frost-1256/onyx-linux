# Kernel patches for 6.18

For the branch `mainline-6.18`; the ones for 7.4 are in `../patches-7.4`, which
has these too. Kept for the explanations.

Changes to the android17-6.18 onyx tree (`hanaretamae/android_kernel_amazon_mt8168`,
on top of 4e764795313e). Apply with `git apply` before `mainline/build.sh`.

| Patch | Why |
|---|---|
| 0001 | A race at boot: display probes before its SMI larb is bound, NULL dereference in `mtk_smi_larb_resume()`, no display, and udev holds the boot for 180 s. |
| 0002, 0003 | The TAH/TG/BOE panel of the 2 GiB board (LCM vendor 0xd) and its DSI timings, as LK sets them. The supplies go on and off in the vendor's order. |
| 0004 | mediatek-drm replaces simpledrm on LK's framebuffer. |
| 0005 | The vendor connectivity adapter must not use the vendor pinctrl API. |
| 0006 | Dark streaks in the top right and bottom left corners. The gamma block of MT8168/MT8365 (as MT6761, MT6765) has a mask for panels with round corners. It comes up enabled with a random width for every line, and shows as soon as a gamma table is loaded, which happens at login. The vendor driver writes 0 to 0x34 (`GAMMA_ROUND_CORNER`), and now this one does too. `tools/masktest` shows the effect with the block's own checksum. |
| 0007 | No sound card: the MT6357 codec driver had only a platform alias, but its MFD device has a DT node and announces an OF one, so udev never loaded the module and the card stayed deferred. |
| 0008 | The jack detection driver of the onyx tree reports an input switch only. PipeWire wants the card's jack control, so the driver is an ASoC component too and the card has a "Headphone Jack". Not yet tested with a plug. |
| 0009 | The SRAM supply of the CPU never moved from 0.9 V: the selector of the two VSRAM LDOs is in bits 0-6 of `LDO_VSRAM_CON0/1`, the driver wrote bits 8-14 (that is where the read-only status register has it). Above 1.6 GHz the SRAM would run below the CPU voltage. Checked by writing the field and reading the status back; `tools/cpustep.c` checks all speeds. |
| 0010 | No charging after booting with the cable in: the charge switch (CHG_EN) of the MT6370 is off when the kernel starts (the driver logs "charging was disabled") and nothing turned it on; replugging did. The driver now enables it, with the vendor's long timer and stop-at-full. Also: the battery was shown as full at 4.0 V from an averaged voltage; the present one must agree now (the false reading itself was not reproduced). The 500 mA input limit was the other half: see `TYPEC_TCPCI_MT6370` in `onyx-pmos.config`. |
| 0011 | `/proc/cpuinfo` has a "model name" from the "model" of the CPU nodes in our DTS (MediaTek MT8168). arm64 gives no name, so GNOME Settings showed an empty Processor. |
