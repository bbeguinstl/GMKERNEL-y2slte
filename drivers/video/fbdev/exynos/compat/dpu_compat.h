/* SPDX-License-Identifier: GPL-2.0 */
/* 4.19 BSP names the Exynos 990 DPU/panel code still uses; forced in by the Makefile. */
#ifndef __EXYNOS_DPU_COMPAT_H
#define __EXYNOS_DPU_COMPAT_H

#include <linux/string.h>
#include <linux/platform_device.h>

/* fbmem stopped sending blank events; decon_blank() sends them itself. */
#define FB_EVENT_BLANK		0x09
#define FB_EARLY_EVENT_BLANK	0x10

/* 4.19 gpio_request_one() direction flags, kept in the panel DT "dir" cells */
#define GPIOF_DIR_OUT		(0 << 0)
#define GPIOF_DIR_IN		(1 << 0)

/*
 * DT interrupts are no longer platform resources; hand the BSP code a
 * resource built from platform_get_irq() so its res->start reads still work.
 */
static inline struct resource *dpu_irq_resource(struct platform_device *pdev,
						unsigned int num)
{
	struct resource *res;
	int irq = platform_get_irq(pdev, num);

	if (irq < 0)
		return NULL;
	res = devm_kzalloc(&pdev->dev, sizeof(*res), GFP_KERNEL);
	if (!res)
		return NULL;
	res->start = res->end = irq;
	res->flags = IORESOURCE_IRQ;
	return res;
}

#endif
