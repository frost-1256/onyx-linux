#!/usr/bin/env python3
"""Pack an Android boot image: header from a working boot image, new kernel, gzip ramdisk."""
import struct, sys

BASE = "boot-pmos.img"          # header + cmdline source
KERNEL = sys.argv[1] if len(sys.argv) > 1 else "kernel-fix2"
RAMDISK = "ramdisk-working.gz"     # gzip initramfs (4.14 has no CONFIG_RD_ZSTD)
OUT = sys.argv[2] if len(sys.argv) > 2 else "boot-pmos2.img"
PAGE = 2048

hdr = bytearray(open(BASE, "rb").read(PAGE))
k = open(KERNEL, "rb").read()
r = open(RAMDISK, "rb").read()

def pad(b):
    return b + b"\0" * (-len(b) % PAGE)

# MediaTek header: only the kernel/ramdisk sizes change; page_size @36 must stay 2048.
struct.pack_into("<I", hdr, 8, len(k))
struct.pack_into("<I", hdr, 16, len(r))

img = bytes(hdr) + pad(k) + pad(r)
open(OUT, "wb").write(img)
print(f"wrote {OUT}: {len(img)} bytes  kernel={len(k)}  ramdisk={len(r)}")
print("cmdline:", bytes(hdr[64:64 + 512]).split(b"\0")[0].decode())
