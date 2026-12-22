#!/usr/bin/env python3
"""Build a fastboot-bootable RAM-boot Android v1 boot image for amazon-onyx.

Never flashes boot or userdata: boot via `fastboot boot boot-omarchy-ram.img`.
Repacks the existing gzip initramfs (ramdisk-working.gz) with init-ram.sh as /init,
then packs an Android boot image v1 using the exact offsets from
aports/device-amazon-onyx/deviceinfo.
"""
import argparse
import gzip
import os
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
INIT_SCRIPT = Path(__file__).resolve().parent / "init-ram.sh"

# From aports/device-amazon-onyx/deviceinfo
PAGE_SIZE = 2048
BASE = 0x40078000
KERNEL_ADDR = (BASE + 0x00008000) & 0xFFFFFFFF
RAMDISK_ADDR = (BASE + 0x14F88000) & 0xFFFFFFFF
SECOND_ADDR = (BASE + 0xBFF88000) & 0xFFFFFFFF
TAGS_ADDR = (BASE + 0x13F88000) & 0xFFFFFFFF
HEADER_VERSION = 1
HEADER_SIZE = 1648  # Android boot header v1 struct size


def pad(data: bytes, page: int = PAGE_SIZE) -> bytes:
    rem = len(data) % page
    return data if rem == 0 else data + b"\x00" * (page - rem)


def build_ramdisk(base_ramdisk: Path, out_ramdisk: Path) -> bytes:
    """Unpack base gzip cpio ramdisk, replace /init with init-ram.sh, repack gzip."""
    with tempfile.TemporaryDirectory(prefix="onyx-ramdisk-") as tmp:
        work = Path(tmp) / "root"
        work.mkdir()
        raw_cpio = gzip.decompress(base_ramdisk.read_bytes())
        # Extract using BSD/GNU-compatible cpio flags
        subprocess.run(
            ["cpio", "-id"],
            input=raw_cpio,
            cwd=work,
            stderr=subprocess.DEVNULL,
            check=False,
        )
        if not (work / "bin" / "busybox").exists() and not (work / "usr" / "bin" / "busybox").exists():
            raise RuntimeError(f"Failed to extract busybox from {base_ramdisk}")
        init_dst = work / "init"
        shutil.copy2(INIT_SCRIPT, init_dst)
        os.chmod(init_dst, 0o755)

        # Repack in newc format (must include symlinked dirs like bin->usr/bin, lib->usr/lib!)
        files = []
        for root, dirs, filenames in os.walk(work, followlinks=False):
            rel_root = os.path.relpath(root, work)
            if rel_root != ".":
                files.append(rel_root)
            for d in sorted(dirs):
                d_path = os.path.join(root, d)
                if os.path.islink(d_path):
                    files.append(os.path.join(rel_root, d) if rel_root != "." else d)
            for name in sorted(filenames):
                files.append(os.path.join(rel_root, name) if rel_root != "." else name)
        file_list = ("\n".join(files) + "\n").encode()
        proc = subprocess.run(
            ["cpio", "-o", "-H", "newc"],
            input=file_list,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            cwd=work,
            check=True,
        )
        gz = gzip.compress(proc.stdout, compresslevel=6)
        out_ramdisk.write_bytes(gz)
        return gz


def make_boot_header_v1(kernel_size: int, ramdisk_size: int, cmdline: str) -> bytes:
    """Construct an Android boot image v1 header (2048-byte page)."""
    cmd_bytes = cmdline.encode("ascii")
    if len(cmd_bytes) > 511:
        raise ValueError("cmdline exceeds 511 bytes")
    hdr = bytearray(PAGE_SIZE)
    hdr[0:8] = b"ANDROID!"
    struct.pack_into(
        "<IIIIIIIIII",
        hdr,
        8,
        kernel_size,
        KERNEL_ADDR,
        ramdisk_size,
        RAMDISK_ADDR,
        0,            # second_size
        SECOND_ADDR,
        TAGS_ADDR,
        PAGE_SIZE,
        HEADER_VERSION,
        0,            # os_version
    )
    # name[16] at offset 48..64 (empty)
    hdr[64 : 64 + len(cmd_bytes)] = cmd_bytes
    # header_size for v1 at offset 1632 (after id[32] @576 and extra_cmdline[1024] @608)
    struct.pack_into("<I", hdr, 1632, HEADER_SIZE)
    return bytes(hdr)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--kernel", type=Path, default=REPO_ROOT / "vmlinuz", help="Kernel Image.gz-dtb")
    ap.add_argument("--base-ramdisk", type=Path, default=REPO_ROOT / "ramdisk-working.gz", help="Base gzip initramfs")
    ap.add_argument("--out", type=Path, default=REPO_ROOT / "omarchy-ram" / "boot-omarchy-ram.img", help="Output boot image")
    ap.add_argument("--nfs", default="", help="Optional USB NFSv4 root, e.g. 172.16.42.2:/export/omarchy")
    ap.add_argument("--http", default="", help="Optional USB HTTP rootfs tar.gz URL")
    ap.add_argument("--extra-cmdline", default="", help="Extra kernel command line arguments")
    args = ap.parse_args()

    cmdline_parts = ["bootopt=64S3,32N2,64N2", "console=tty0", "console=ttyMT0,921600n1"]
    if args.nfs:
        cmdline_parts.append(f"onyx_nfs={args.nfs}")
    if args.http:
        cmdline_parts.append(f"onyx_http={args.http}")
    if args.extra_cmdline:
        cmdline_parts.append(args.extra_cmdline)
    cmdline = " ".join(cmdline_parts)

    args.out.parent.mkdir(parents=True, exist_ok=True)
    ramdisk_out = args.out.with_suffix(".ramdisk.gz")

    kernel_bytes = args.kernel.read_bytes()
    ramdisk_bytes = build_ramdisk(args.base_ramdisk, ramdisk_out)
    hdr = make_boot_header_v1(len(kernel_bytes), len(ramdisk_bytes), cmdline)

    img = hdr + pad(kernel_bytes) + pad(ramdisk_bytes)
    args.out.write_bytes(img)

    print(f"Wrote {args.out} ({len(img)} bytes)")
    print(f"  kernel  : {len(kernel_bytes)} bytes ({args.kernel.name})")
    print(f"  ramdisk : {len(ramdisk_bytes)} bytes ({ramdisk_out.name})")
    print(f"  cmdline : {cmdline}")
    print(f"Boot in RAM (no flash): fastboot boot {args.out}")


if __name__ == "__main__":
    main()
