"""Make PINCTRL_MT8168 available (its prompt is gated on an undefined symbol)
and turn it on in the defconfig."""
import sys

APK = "/home/shashwath/pmaports/device/testing/linux-amazon-onyx/APKBUILD"
CFG = "/home/shashwath/pmaports/device/testing/linux-amazon-onyx/config-amazon-onyx.aarch64"

BLOCK = '''
	# pmOS: the MT8168 pin controller is gated on ARCH_MT8168 (undefined in
	# this tree) and defaults off; make it visible and default on. Without it
	# the consys/WMT power-on path derefs a NULL pinctrl state and panics.
	sed -i -e 's/^\\tbool "Mediatek MT8168 pin control".*/\\tbool "Mediatek MT8168 pin control"/' \\\n\t\t-e 's/^\\tdefault ARCH_MT8168$/\\tdefault y/' \\\n\t\t"$builddir/drivers/pinctrl/mediatek/Kconfig"
'''

s = open(APK).read()
if "PINCTRL_MT8168" not in s:
    marker = "\tREPLACE_GCCH=0"
    if marker not in s:
        print("marker missing", file=sys.stderr)
        sys.exit(1)
    s = s.replace(marker, BLOCK + marker, 1)
    open(APK, "w").write(s)
    print("apkbuild patched")
else:
    print("apkbuild already patched")

c = open(CFG).read().splitlines()
for sym, val in (("CONFIG_PINCTRL_MTK", "y"), ("CONFIG_PINCTRL_MT8168", "y")):
    line = f"{sym}={val}"
    c = [ln for ln in c if not ln.startswith(sym + "=") and ln != f"# {sym} is not set"]
    c.append(line)
open(CFG, "w").write("\n".join(c) + "\n")
print("config updated")
