// Symbol shim for the stock FireOS wlan_drv_gen4m.ko on this 4.14.87 kernel.
//
// The FireOS kernel exports two symbols that the vendor Wi-Fi driver imports but
// this kernel does not have:
//   - log_timer_to_vitals_v2      Amazon vitals logging, only used for telemetry
//   - cfg80211_external_auth_request  cfg80211 backport used for SAE/external auth
//
// Both are stubbed out: logging is a no-op and external auth reports
// -EOPNOTSUPP, which only disables SAE offload (PSK/normal WPA2 is unaffected).
// Module symbol CRCs are patched on the driver side, see patch_versions.py.

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/netdevice.h>
#include <linux/errno.h>

int log_timer_to_vitals_v2(unsigned long arg0, unsigned long arg1)
{
	return 0;
}
EXPORT_SYMBOL(log_timer_to_vitals_v2);

int cfg80211_external_auth_request(struct net_device *dev, void *params)
{
	return -EOPNOTSUPP;
}
EXPORT_SYMBOL(cfg80211_external_auth_request);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Missing-symbol shim for the stock MT6631 wlan driver");
