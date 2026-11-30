"""Add the two symbols the stock MT8168 WLAN module needs to the APKBUILD."""
import sys

PATH = "/home/shashwath/pmaports/device/testing/linux-amazon-onyx/APKBUILD"

BLOCK = '''
	# pmOS: symbols required by the stock MediaTek gen4m WLAN module but
	# missing from this 4.14 tree: bcmp() (added in 5.x) and the cfg80211
	# external-auth API (added in 4.19, used for SAE).
	cat >> "$builddir/lib/string.c" <<'PMBCMP'
#include <linux/export.h>

int bcmp(const void *s1, const void *s2, size_t n)
{
	return memcmp(s1, s2, n);
}
EXPORT_SYMBOL(bcmp);
PMBCMP
	cat >> "$builddir/net/wireless/core.c" <<'PMEXTAUTH'

/* pmOS: stub for the cfg80211 external auth API; not supported on 4.14. */
int cfg80211_external_auth_request(struct wireless_dev *wdev, void *params,
				   gfp_t gfp)
{
	return -EOPNOTSUPP;
}
EXPORT_SYMBOL(cfg80211_external_auth_request);
PMEXTAUTH
'''

s = open(PATH).read()
if "PMBCMP" in s:
    print("already patched")
    sys.exit(0)

marker = "\tREPLACE_GCCH=0"
if marker not in s:
    print("marker missing", file=sys.stderr)
    sys.exit(1)

s = s.replace(marker, BLOCK + marker, 1)
open(PATH, "w").write(s)
print("patched")
