/* SPDX-License-Identifier: GPL-2.0 */
/* The of_gpio API was removed upstream; the BSP panel code still uses GPIO numbers. */
#ifndef __EXYNOS_DPU_OF_GPIO_H
#define __EXYNOS_DPU_OF_GPIO_H

#include <linux/gpio.h>
#include <linux/gpio/driver.h>
#include <linux/of.h>

enum of_gpio_flags {
	OF_GPIO_ACTIVE_LOW = 0x1,
};

static inline int of_get_named_gpio_flags(const struct device_node *np,
		const char *propname, int index, enum of_gpio_flags *flags)
{
	struct of_phandle_args args;
	struct gpio_device *gdev;
	int ret;

	ret = of_parse_phandle_with_args(np, propname, "#gpio-cells", index, &args);
	if (ret)
		return ret;

	gdev = gpio_device_find_by_fwnode(of_fwnode_handle(args.np));
	of_node_put(args.np);
	if (!gdev)
		return -EPROBE_DEFER;

	if (flags)
		*flags = args.args_count > 1 ? args.args[1] & OF_GPIO_ACTIVE_LOW : 0;
	ret = gpio_device_get_base(gdev) + args.args[0];
	gpio_device_put(gdev);
	return ret;
}

static inline int of_get_named_gpio(const struct device_node *np,
				    const char *propname, int index)
{
	return of_get_named_gpio_flags(np, propname, index, NULL);
}

static inline int of_get_gpio_flags(const struct device_node *np, int index,
				    enum of_gpio_flags *flags)
{
	return of_get_named_gpio_flags(np, "gpios", index, flags);
}

static inline int of_gpio_count(const struct device_node *np)
{
	return of_count_phandle_with_args(np, "gpios", "#gpio-cells");
}

#endif
