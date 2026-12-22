#!/usr/bin/env python3
"""Build the recovery image that boots the vendor 4.14 kernel into the panel test.

Usage: build.py <lineage recovery.img> <dir with busybox, unudhcpd, musl> <fbshow> <pic.bgra> <out.img>

Kernel, DTBs, addresses and command line are the LineageOS recovery's own; only
the ramdisk is replaced, so LK treats it like the original recovery.

It shows a picture, blanks the panel on the power button (keyblank), and gives a
shell over USB (nc 172.16.42.1 2323). mmio414.ko adds /proc/mmio for mmioread,
i2cread reads the MT6370, so the vendor's live registers can be compared with
regdump's on 6.18. No partition is mounted. To run it: save the recovery
partition, write the image there, put "boot-recovery" in misc and reboot. LK
clears misc, so the next reboot is a normal one; the system also reboots by
itself after 5 minutes without a connection, or after 90. Then write the saved
recovery partition back.
"""
import gzip, hashlib, os, struct, sys

rec, rd, fbshow, pic, out = sys.argv[1:]
here = os.path.dirname(os.path.realpath(__file__))
cpio = bytearray()
ino = 0

def add(name, data=b"", mode=0o100755, rdev=(0, 0)):
    global ino
    ino += 1
    n = name.encode() + b"\0"
    cpio.extend(b"070701" + b"".join(b"%08X" % v for v in
        (ino, mode, 0, 0, 1, 0, len(data), 0, 0, *rdev, len(n), 0)) + n)
    cpio.extend(b"\0" * (-len(cpio) % 4) + data)
    cpio.extend(b"\0" * (-len(cpio) % 4))

rb = lambda *p: open(os.path.join(*p), "rb").read()
for d in ("bin", "lib", "dev", "proc", "sys", "tmp", "config"):
    add(d, mode=0o040755)
add("dev/console", mode=0o020600, rdev=(5, 1))
add("dev/null", mode=0o020666, rdev=(1, 3))
add("dev/kmsg", mode=0o020600, rdev=(1, 11))
add("init", rb(here, "init"))
add("bin/remote", rb(here, "remote"))
add("bin/busybox", rb(rd, "bin/busybox"))
add("bin/unudhcpd", rb(rd, "bin/unudhcpd"))
add("lib/ld-musl-aarch64.so.1", rb(rd, "lib/ld-musl-aarch64.so.1"))
add("lib/libc.musl-aarch64.so.1", b"ld-musl-aarch64.so.1", mode=0o120777)
add("bin/fbshow", rb(fbshow))
add("pic.bgra", rb(pic), mode=0o100644)
add("TRAILER!!!", mode=0)
ramdisk = gzip.compress(bytes(cpio), 9, mtime=0)

img = rb(rec)
hdr = bytearray(img[:2048])
assert hdr[:8] == b"ANDROID!" and struct.unpack_from("<I", hdr, 36)[0] == 2048
ksize = struct.unpack_from("<I", hdr, 8)[0]
kernel = img[2048:2048 + ksize]
struct.pack_into("<I", hdr, 16, len(ramdisk))
sha = hashlib.sha1()
for blob in (kernel, ramdisk, b""):
    sha.update(blob)
    sha.update(struct.pack("<I", len(blob)))
sha.update(struct.pack("<I", 0))
hdr[576:608] = sha.digest().ljust(32, b"\0")
struct.pack_into("<IQ", hdr, 1632, 0, 0)  # no recovery dtbo
pad = lambda b: bytes(b) + b"\0" * (-len(b) % 2048)
image = pad(hdr) + pad(kernel) + pad(ramdisk)
open(out, "wb").write(image)
print(f"{out}: {len(image)} bytes, ramdisk {len(ramdisk)}")
