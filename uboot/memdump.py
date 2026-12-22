#!/usr/bin/env python3
"""Dump physical memory through kaeru's 'fastboot oem mem read' (0x400 bytes per call).
Usage: memdump.py <addr> <len> <out>"""
import re, subprocess, sys
addr, length, out = int(sys.argv[1], 0), int(sys.argv[2], 0), sys.argv[3]
buf = bytearray()
for a in range(addr, addr + length, 0x400):
    n = min(0x400, addr + length - a)
    r = subprocess.run(["fastboot", "oem", "mem", "read", hex(a), hex(n)],
                       capture_output=True, text=True, timeout=20)
    for line in (r.stdout + r.stderr).splitlines():
        m = re.match(r"\(bootloader\) ([0-9A-F]{8})  ((?:[0-9a-f]{2} ?)+)", line)
        if m:
            buf += bytes.fromhex(m.group(2).replace(" ", ""))
open(out, "wb").write(buf)
print(f"{len(buf):#x} bytes")
