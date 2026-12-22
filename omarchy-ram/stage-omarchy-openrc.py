#!/usr/bin/env python3
"""Stage the Amazon Fire HD 8 (2020, onyx) OpenRC + X11-fbdev/labwc + paranoid-net
compatibility overlay onto an extracted Omarchy A (or Arch ARM / pmOS) rootfs.

Fixes applied offline to the target rootfs:
  1. No /dev/dri: installs 10-fbdev.conf + onyx-omarchy-session (Xorg fbdev ->
     labwc on WLR_BACKENDS=x11 + WLR_RENDERER=pixman) + bwrap-shim.
  2. OpenRC instead of systemd: installs /etc/inittab and OpenRC services
     (paranoid-net, usbnet, mtk-wifi, omarchy-session) and enables them in
     /etc/runlevels/default.
  3. Android paranoid networking: adds inet (gid 3003) and net_raw (gid 3004)
     to /etc/group and enrolls tablet, greeter, dbus, networkmanager, and all
     regular users (uid 1000..59999) offline + via paranoid-net at boot.
"""
import argparse
import os
import shutil
import stat
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
OVERLAY_DIR = Path(__file__).resolve().parent / "overlay"
DEVICE_DIR = REPO_ROOT / "aports" / "device-amazon-onyx"


def copy_file(src: Path, dst: Path, mode: int) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)
    os.chmod(dst, mode)


def ensure_symlink(target: str, link_path: Path) -> None:
    link_path.parent.mkdir(parents=True, exist_ok=True)
    if link_path.is_symlink() or link_path.exists():
        link_path.unlink()
    os.symlink(target, link_path)


def patch_android_network_groups(rootfs: Path) -> None:
    """Offline fix for CONFIG_ANDROID_PARANOID_NETWORK (gid 3003/3004)."""
    passwd_path = rootfs / "etc" / "passwd"
    group_path = rootfs / "etc" / "group"
    if not group_path.exists():
        return

    users = {"tablet", "greeter", "dbus", "networkmanager"}
    if passwd_path.exists():
        for line in passwd_path.read_text().splitlines():
            parts = line.split(":")
            if len(parts) >= 3 and parts[2].isdigit():
                uid = int(parts[2])
                if 1000 <= uid < 60000:
                    users.add(parts[0])
        existing_users = {l.split(":")[0] for l in passwd_path.read_text().splitlines() if ":" in l}
        users = users & existing_users

    lines = group_path.read_text().splitlines()
    for name, gid in (("inet", "3003"), ("net_raw", "3004")):
        found = False
        new_lines = []
        for line in lines:
            parts = line.split(":")
            if len(parts) >= 4 and (parts[2] == gid or parts[0] == name):
                members = [m for m in parts[3].split(",") if m]
                for u in sorted(users):
                    if u not in members:
                        members.append(u)
                parts[3] = ",".join(members)
                new_lines.append(":".join(parts))
                found = True
            else:
                new_lines.append(line)
        if not found:
            new_lines.append(f"{name}:x:{gid}:{','.join(sorted(users))}")
        lines = new_lines

    group_path.write_text("\n".join(lines) + "\n")


def stage(rootfs: Path, wmtboot_bin: Path | None) -> None:
    rootfs.mkdir(parents=True, exist_ok=True)

    # 1. Copy omarchy-ram overlay files (Xorg fbdev, onyx-omarchy-session, OpenRC services, inittab)
    file_modes = {
        "etc/X11/xorg.conf.d/10-fbdev.conf": 0o644,
        "etc/inittab": 0o644,
        "etc/init.d/omarchy-session": 0o755,
        "etc/init.d/usbnet": 0o755,
        "usr/local/libexec/onyx-omarchy-session": 0o755,
    }
    for rel, mode in file_modes.items():
        copy_file(OVERLAY_DIR / rel, rootfs / rel, mode)

    # 2. Copy shared onyx device files (paranoid-net, mtk-wifi, bwrap-shim, NM config)
    copy_file(DEVICE_DIR / "paranoid-net.initd", rootfs / "etc/init.d/paranoid-net", 0o755)
    copy_file(DEVICE_DIR / "mtk-wifi.initd", rootfs / "etc/init.d/mtk-wifi", 0o755)
    copy_file(DEVICE_DIR / "bwrap-shim", rootfs / "usr/local/bin/bwrap", 0o755)
    copy_file(DEVICE_DIR / "00-mtk-wifi.conf", rootfs / "etc/NetworkManager/conf.d/00-mtk-wifi.conf", 0o644)

    if wmtboot_bin and wmtboot_bin.exists():
        copy_file(wmtboot_bin, rootfs / "usr/local/bin/wmtboot", 0o755)

    # 3. Enable OpenRC services in default runlevel (no systemd units)
    for svc in ("paranoid-net", "usbnet", "mtk-wifi", "omarchy-session"):
        ensure_symlink(f"/etc/init.d/{svc}", rootfs / "etc/runlevels/default" / svc)

    # 4. Offline /etc/group fix for CONFIG_ANDROID_PARANOID_NETWORK
    patch_android_network_groups(rootfs)

    # 5. Ensure mount point directories exist for RAM boot
    for d, mode in (
        ("proc", 0o555),
        ("sys", 0o555),
        ("dev", 0o755),
        ("run", 0o755),
        ("tmp", 0o1777),
        ("var/log", 0o755),
    ):
        p = rootfs / d
        p.mkdir(parents=True, exist_ok=True)
        os.chmod(p, mode)

    print(f"Staged onyx OpenRC + Omarchy X11-fbdev overlay into {rootfs}")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("rootfs", type=Path, help="Target rootfs directory (or standalone overlay output dir)")
    ap.add_argument("--wmtboot", type=Path, default=None, help="Optional precompiled aarch64 static wmtboot binary")
    args = ap.parse_args()
    stage(args.rootfs, args.wmtboot)


if __name__ == "__main__":
    main()
