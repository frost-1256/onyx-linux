#!/usr/bin/env python3
"""Pack an Android boot image (header v1) the stock onyx LK accepts.

Usage: mkbootimg-onyx.py <payload Image> <appended dtb> <out boot.img> [cmdline] [ramdisk]

The kernel field is gzip(payload) followed by the DTB, as in the stock and
LineageOS boot images; addresses and os_version are those of the LineageOS
boot image this LK boots. bootopt=64S3,32N2,64N2 makes LK start a 64-bit
kernel. A minimal (empty) gzip'd cpio is used as the ramdisk.
"""
import gzip, hashlib, struct, sys

payload, dtb, out = sys.argv[1:4]
cmdline = (sys.argv[4] if len(sys.argv) > 4 else "bootopt=64S3,32N2,64N2").encode()
PAGE = 2048

gz = bytearray(gzip.compress(open(payload, "rb").read(), 9, mtime=0))
gz[9] = 3  # OS = Unix, as gzip(1) writes and the stock/LineageOS images have
kernel = bytes(gz) + open(dtb, "rb").read()
# newc cpio with only the trailer
def cpio_entry(name, data=b"", mode=0):
    name = name.encode() + b"\0"
    hdr = b"070701" + b"".join(b"%08X" % v for v in
        (0, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(name), 0))
    e = hdr + name
    e += b"\0" * ((4 - len(e) % 4) % 4) + data
    return e + b"\0" * ((4 - len(e) % 4) % 4)
ramdisk = gzip.compress(cpio_entry("TRAILER!!!"), 9, mtime=0)
if len(sys.argv) > 5:
    ramdisk = open(sys.argv[5], "rb").read()

def pad(b):
    return b + b"\0" * ((PAGE - len(b) % PAGE) % PAGE)

sha = hashlib.sha1()
for blob in (kernel, ramdisk, b""):
    sha.update(blob)
    sha.update(struct.pack("<I", len(blob)))
sha.update(struct.pack("<I", 0))  # recovery dtbo size (v1)
hdr = struct.pack("<8s10I16s512s32s1024sIQI",
    b"ANDROID!", len(kernel), 0x40080000, len(ramdisk), 0x55000000,
    0, 0, 0x54000000, PAGE, 1, 0x220001ac,
    b"", cmdline[:512], sha.digest().ljust(32, b"\0"), cmdline[512:],
    0, 0, 1648)
with open(out, "wb") as f:
    f.write(pad(hdr) + pad(kernel) + pad(ramdisk))
print(f"{out}: kernel 0x{len(kernel):x} bytes, ramdisk 0x{len(ramdisk):x}")
