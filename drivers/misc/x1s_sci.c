// SPDX-License-Identifier: GPL-2.0
/*
 * x1slte: undo the LLC policy a stock 4.19 kernel (TWRP) left in the APM
 * firmware. Stock exynos-sci allocates LLC_REGION_LIT_MID_ALL at boot over
 * ACPM channel 10; the APM survives a warm reset, so the next 7.x boot runs
 * the GPU with an LLC it never set up (SHAREABILITY_FAULT storm, softlockup).
 * Message format from the 4.19 include/soc/samsung/exynos-sci.h.
 */
#include <linux/firmware/samsung/exynos-acpm-protocol.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include "../firmware/samsung/exynos-acpm.h"

#define SCI_CHAN		10
#define SCI_LLC_REGION_ALLOC	3
#define SCI_LLC_EN		4
#define SCI_RET_EN		5
#define SCI_LLC_REGION_DEALLOC	6
#define SCI_IPC_GET		0
#define SCI_IPC_SET		1
#define LLC_REGION_LIT_MID_ALL	2

static int sci_xfer(struct acpm_handle *h, u32 idx, u32 dir, u32 data, u32 *ret)
{
	struct acpm_xfer xfer = {0};
	u32 cmd[4] = { (idx & 0x3f) | ((data & 0x3f) << 6) | ((dir & 1) << 12) };
	int err;

	acpm_set_xfer(&xfer, cmd, ARRAY_SIZE(cmd), SCI_CHAN, true);
	err = acpm_do_xfer(h, &xfer);
	if (!err)
		*ret = xfer.rxd[1];
	return err;
}

static void sci_show(struct device *dev, struct acpm_handle *h, const char *when)
{
	static const struct { u32 idx; const char *name; } q[] = {
		{ SCI_LLC_EN, "llc_en" }, { SCI_LLC_REGION_ALLOC, "region" }, { SCI_RET_EN, "ret_en" },
	};
	int i, err;
	u32 r = 0;

	for (i = 0; i < ARRAY_SIZE(q); i++) {
		err = sci_xfer(h, q[i].idx, SCI_IPC_GET, 0, &r);
		dev_info(dev, "%s %s=%u (raw %#x err %d)\n", when, q[i].name,
			 (r >> 6) & 0x3f, r, err);
	}
}

static int x1s_sci_probe(struct platform_device *pdev)
{
	struct acpm_handle *h = devm_acpm_get_by_phandle(&pdev->dev);
	u32 r = 0;
	int err;

	if (IS_ERR(h))
		return dev_err_probe(&pdev->dev, PTR_ERR(h), "no ACPM\n");

	sci_show(&pdev->dev, h, "before");
	/* what stock exynos-sci does on suspend: production path, the APM flushes */
	err = sci_xfer(h, SCI_LLC_REGION_DEALLOC, SCI_IPC_SET, LLC_REGION_LIT_MID_ALL, &r);
	dev_info(&pdev->dev, "dealloc LIT_MID_ALL: err %d raw %#x\n", err, r);
	sci_show(&pdev->dev, h, "after");
	return 0;
}

static const struct of_device_id x1s_sci_of_match[] = {
	{ .compatible = "samsung,x1s-sci-reset" },
	{ }
};

static struct platform_driver x1s_sci_driver = {
	.probe = x1s_sci_probe,
	.driver = { .name = "x1s-sci", .of_match_table = x1s_sci_of_match },
};
builtin_platform_driver(x1s_sci_driver);
