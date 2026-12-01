#!/usr/bin/env python3
"""Rewrite modversion CRCs in a .ko so it can load on our kernel.

The stock FireOS wlan_drv_gen4m.ko was built against a kernel whose
cfg80211_external_auth_request / log_timer_to_vitals_v2 had different
prototypes, so CONFIG_MODVERSIONS rejects it. Each struct modversion_info
entry in __versions is { u64 crc; char name[64]; }, so an entry is
recognisable by its NUL-padded 64-byte name field.
"""
import struct
import sys

WANT = {
    "cfg80211_external_auth_request": 0xC604D869,
    "log_timer_to_vitals_v2": 0x143CE2E4,
}
# MODULE_NAME_LEN differs between kernel versions (64 - sizeof(long) in 4.14)
NAME_LENS = (56, 64, 48)


def patch(path):
    d = bytearray(open(path, "rb").read())
    patched = []
    for name, crc in WANT.items():
        nb = name.encode()
        i = d.find(nb)
        while i != -1:
            name_end = i + len(nb)
            for flen in NAME_LENS:
                field_end = i + flen
                if field_end <= len(d) and not any(d[name_end:field_end]):
                    old = struct.unpack_from("<Q", d, i - 8)[0]
                    if old != crc:
                        struct.pack_into("<Q", d, i - 8, crc)
                        patched.append((name, old, crc))
                    break
            i = d.find(nb, i + 1)
    open(path, "wb").write(d)
    for name, old, new in patched:
        print(f"patched {name}: 0x{old:08x} -> 0x{new:08x}")
    if not patched:
        print("nothing patched")
    return patched


if __name__ == "__main__":
    sys.exit(0 if patch(sys.argv[1]) else 1)
