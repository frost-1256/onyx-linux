#!/usr/bin/env python3
"""Wrap a payload in the LineageOS kernel Image so the onyx LK runs it.

LK will not execute small Images, so we keep the full LineageOS Image, point
its code1 branch at a trampoline appended at the end, and let the trampoline
copy the payload to 0x40080000. Usage: wrap-lineage.py <lineage-Image> <tramp.bin> <payload> <out>
"""
import struct, sys
img = bytearray(open(sys.argv[1], 'rb').read())
tramp = bytearray(open(sys.argv[2], 'rb').read())
pay = open(sys.argv[3], 'rb').read()
pay += b'\0' * (-len(pay) % 8)
tramp[-8:] = struct.pack('<Q', len(pay))
off = (len(img) + 0xfff) & ~0xfff
img += b'\0' * (off - len(img))
img[4:8] = struct.pack('<I', 0x14000000 | ((off - 4) // 4))
img += tramp + pay
open(sys.argv[4], 'wb').write(img)
print(f'trampoline at {off:#x}, payload {len(pay):#x} bytes, image {len(img):#x}')
