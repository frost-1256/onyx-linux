#!/usr/bin/env python3
"""Make Phosh's rotate button turn the screen to 90 degrees ("Landscape Right"
in the settings) instead of 270, which on_rotate_clicked() in
src/quick-settings.c has fixed. An upgrade of the phosh package undoes this.

Usage: phosh-landscape-90.py <in> <out>   (aarch64 phosh or libphosh)
"""
import re, struct, sys

CMP = 0x7100001F                # cmp w0, #0
data = bytearray(open(sys.argv[1], "rb").read())
hits = []
for m in re.finditer(re.escape(struct.pack("<I", CMP)), data):
    if m.start() % 4:
        continue
    w = struct.unpack_from("<6I", data, m.start()) if m.start() + 24 <= len(data) else ()
    # mov wN, #3 / csel wN, wzr, wN, ne in the next instructions
    for i, x in enumerate(w[1:], 1):
        if x & ~0x1F == 0x52800060:
            n = x & 0x1F
            if (0x1A801000 | n << 16 | 31 << 5 | n) in w[i + 1:]:
                hits.append((m.start() + 4 * i, n))
if len(hits) != 1:
    sys.exit(f"{sys.argv[1]}: {len(hits)} matches, expected 1: not changed")
off, n = hits[0]
struct.pack_into("<I", data, off, 0x52800020 | n)
open(sys.argv[2], "wb").write(data)
print(f"{sys.argv[1]}: mov w{n}, #3 -> #1 at {off:#x}")
