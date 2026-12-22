# Kernel patches for 7.4

For Linux 7.4 from kernel.org with the `onyx/` directory of
`hanaretamae/android_kernel_amazon_mt8168` (4e764795313e, which has the vendor
Wi-Fi and Bluetooth modules) copied into it. Apply in order with `git apply`;
0051, 0052, 0063, 0067 and 0068 change files in `onyx/`.

| Patches | What |
|---|---|
| Author `hanaretamae` | Changes of the 6.18 onyx tree, carried over to 7.4. Their messages name the original patch. "PARTIAL" ones did not apply completely; 0040 has the rest. |
| 0041 to 0049 | Our patches for 6.18, explained in `../patches/README.md`. |
| 0050 | Accelerometer: an IIO driver for the mCube MC3416. |
| 0051, 0052, 0063 | The vendor Wi-Fi/Bluetooth modules on 7.4. |
| 0054, 0056 to 0059 | Cameras: two GC2375H that share an address, 8-bit Bayer output, and what libcamera needs. |
| 0060 to 0062 | Video codecs: MediaTek's Linux daemon instead of Android's, the encoder with GStreamer, and a leak of 20 MB per played video. |
| 0064 | No M4U faults at boot: the bootloader's framebuffer is mapped before translation starts. |
| 0065 | USB no longer blocks suspend. |
| 0066 | One boot of eight had no display: the OVL's clock was gated while it was still reading the bootloader's framebuffer. |
| 0067 | Wi-Fi heard almost nothing for up to 20 s after joining, so DHCP was slow or failed: the driver told the firmware about the association only after the first beacon, and the receiver slept until then. |
| 0068 | The Wi-Fi driver logs 25 lines per second less, so the kernel log needs 1 MiB instead of 19. |

Checked by applying them to the two public trees: the result is the source of
the kernel that runs on the test tablet.
