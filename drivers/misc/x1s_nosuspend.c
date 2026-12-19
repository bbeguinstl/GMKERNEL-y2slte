// SPDX-License-Identifier: GPL-2.0
/*
 * shortcut: system suspend never resumes on this port yet (screen off for a few
 * seconds hangs the phone, watchdog included). Hold a wakeup source so every
 * suspend attempt aborts; drop this once suspend/resume works.
 */
#include <linux/init.h>
#include <linux/device.h>

static int __init x1s_nosuspend_init(void)
{
	struct wakeup_source *ws = wakeup_source_register(NULL, "x1s_nosuspend");

	if (!ws)
		return -ENOMEM;
	__pm_stay_awake(ws);
	return 0;
}
late_initcall(x1s_nosuspend_init);
