/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The vendor kernel's per-class PM QoS (CPU cluster minimum frequencies, bus
 * and ABOX throughput). Mainline has none of these classes.
 * shortcut: requests and notifiers do nothing, so ABOX gets no CPU/bus boost and
 * no clock change from PM_QOS_AUD_THROUGHPUT; wire the ABOX clock directly if
 * playback needs another rate than S-Boot's.
 */
#ifndef __ABOX_PM_QOS_COMPAT_H
#define __ABOX_PM_QOS_COMPAT_H
#include <linux/notifier.h>
#include <linux/pm_qos.h>

enum {
	PM_QOS_CLUSTER0_FREQ_MIN = 100,
	PM_QOS_CLUSTER1_FREQ_MIN,
	PM_QOS_CLUSTER2_FREQ_MIN,
	PM_QOS_DEVICE_THROUGHPUT,
	PM_QOS_BUS_THROUGHPUT,
	PM_QOS_AUD_THROUGHPUT,
};

static inline void pm_qos_add_request(struct pm_qos_request *req, int class,
				      s32 value) { }
static inline void pm_qos_update_request(struct pm_qos_request *req,
					 s32 value) { }
static inline void pm_qos_remove_request(struct pm_qos_request *req) { }
static inline int pm_qos_request_active(struct pm_qos_request *req)
{
	return 0;
}
static inline int pm_qos_add_notifier(int class, struct notifier_block *nb)
{
	return 0;
}
static inline int pm_qos_request(int class)
{
	return 0;
}
#endif
