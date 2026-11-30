"""Insert the module.c ADRP-relocation patch into the linux-amazon-onyx APKBUILD."""
import sys

PATH = "/home/shashwath/pmaports/device/testing/linux-amazon-onyx/APKBUILD"
MARK = "pmOS: ignore module CRCs */'"

NEW = (
    "\t# pmOS: always handle ADRP relocations (R_AARCH64_ADR_PREL_PG_HI21/NC); the\n"
    "\t# Cortex-A53 843419 workaround otherwise compiles the handlers out, and the\n"
    "\t# stock vendor connectivity modules need them.\n"
    "\tsed -i 's/^#ifndef CONFIG_ARM64_ERRATUM_843419$/#if 1 \\/* pmOS: vendor ADRP relocs *\\//' \\\n"
    "\t\t\"$builddir/arch/arm64/kernel/module.c\"\n"
)

lines = open(PATH).read().splitlines(keepends=True)
if any("vendor ADRP relocs" in ln for ln in lines):
    print("already patched")
    sys.exit(0)

for i, ln in enumerate(lines):
    if MARK in ln:
        insert_at = i + 1
        break
else:
    print("marker not found", file=sys.stderr)
    sys.exit(1)

# skip the continuation line of the marked sed
while lines[insert_at].lstrip().startswith('"$builddir/'):
    insert_at += 1

lines.insert(insert_at, NEW)
open(PATH, "w").write("".join(lines))
print("patched after line", insert_at)
print(NEW)
