/*
 * linux/drivers/video/fbdev/exynos/dpu30/panels/exynos_panel_drv.c
 *
 * Exynos Common Panel Driver
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <asm/byteorder.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/err.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/gpio/consumer.h>

#include "exynos_panel_drv.h"

int dpu_panel_log_level = 7;

struct exynos_panel_device *panel_drvdata[MAX_PANEL_DRV_SUPPORT];
EXPORT_SYMBOL(panel_drvdata);

static struct exynos_panel_ops *panel_list[MAX_PANEL_SUPPORT];

static struct of_device_id exynos_panel_of_match[] = {
	{ .compatible = "samsung,exynos-panel" },
	{ }
};

MODULE_DEVICE_TABLE(of, exynos_panel_of_match);

static int exynos_backlight_get_brightness(struct backlight_device *bl)
{
	return bl->props.brightness;
}

static int exynos_backlight_update_status(struct backlight_device *bl)
{
	int brightness = bl->props.brightness;
	struct dsim_device *dsim;
	struct exynos_panel_device *panel;

	panel = dev_get_drvdata(&bl->dev);
	dsim = get_dsim_drvdata(panel->id);

	DPU_INFO_PANEL("%s: panel-%d, brightness = %d\n", __func__, panel->id,
			brightness);
#if 0
	if (bl->props.power != FB_BLANK_UNBLANK ||
			bl->props.fb_blank != FB_BLANK_UNBLANK ||
			bl->props.state & BL_CORE_FBBLANK)
		brightness = 0;
#endif

	if (brightness >= 0) {
		/* brightness bit-depth and para order can be different */
		dsim_call_panel_ops(dsim, EXYNOS_PANEL_IOC_SET_LIGHT, &brightness);
	} else {
		/* DO update brightness using dsim_wr_data */
		/* backlight_off ??? */
		return -EINVAL;
	}

	return 0;

}

static const struct backlight_ops exynos_backlight_ops = {
	.get_brightness	= exynos_backlight_get_brightness,
	.update_status	= exynos_backlight_update_status,
};

static int exynos_panel_parse_gpios(struct exynos_panel_device *panel)
{
struct exynos_panel_resources *res = &panel->res;

res->lcd_reset = devm_gpiod_get_index(panel->dev, NULL, 0, GPIOD_OUT_HIGH);
if (IS_ERR(res->lcd_reset))
return dev_err_probe(panel->dev, PTR_ERR(res->lcd_reset),
     "failed to get panel reset GPIO\n");

res->lcd_power[0] = devm_gpiod_get_index_optional(panel->dev, NULL, 1,
 GPIOD_OUT_LOW);
if (IS_ERR(res->lcd_power[0]))
return dev_err_probe(panel->dev, PTR_ERR(res->lcd_power[0]),
     "failed to get panel power GPIO\n");

res->lcd_power[1] = devm_gpiod_get_index_optional(panel->dev, NULL, 2,
 GPIOD_OUT_LOW);
if (IS_ERR(res->lcd_power[1]))
return dev_err_probe(panel->dev, PTR_ERR(res->lcd_power[1]),
     "failed to get second panel power GPIO\n");

return 0;
}

static int exynos_panel_parse_regulators(struct exynos_panel_device *panel)
{
	struct device *dev = panel->dev;
	struct exynos_panel_resources *res = &panel->res;
	char *str_regulator[MAX_REGULATORS];
	int i;

	for (i = 0; i < MAX_REGULATORS; ++i) {
		res->regulator[i] = NULL;
		str_regulator[i] = NULL;
	}

	if(!of_property_read_string(dev->of_node, "regulator_1p8v",
				(const char **)&str_regulator[0])) {
		res->regulator[0] = regulator_get(dev, str_regulator[0]);
		if (IS_ERR(res->regulator[0])) {
			DPU_ERR_PANEL("panel regulator 1.8V get failed\n");
			res->regulator[0] = NULL;
		}
	}
	DPU_INFO_PANEL("get regulator 1.8V");

	if(!of_property_read_string(dev->of_node, "regulator_3p3v",
				(const char **)&str_regulator[1])) {
		res->regulator[1] = regulator_get(dev, str_regulator[1]);
		if (IS_ERR(res->regulator[1])) {
			DPU_ERR_PANEL("panel regulator 3.3V get failed\n");
			res->regulator[1] = NULL;
		}
	}
	DPU_INFO_PANEL("get regulator 3.3V");

	return 0;
}

static int exynos_panel_reset(struct exynos_panel_device *panel)
{
struct gpio_desc *reset = panel->res.lcd_reset;

gpiod_set_value_cansleep(reset, 1);
usleep_range(5000, 6000);
gpiod_set_value_cansleep(reset, 0);
usleep_range(5000, 6000);
gpiod_set_value_cansleep(reset, 1);
usleep_range(10000, 11000);

return 0;
}

static int exynos_panel_set_power(struct exynos_panel_device *panel, bool on)
{
struct exynos_panel_resources *res = &panel->res;

if (!on)
gpiod_set_value_cansleep(res->lcd_reset, 0);

if (res->lcd_power[0]) {
gpiod_set_value_cansleep(res->lcd_power[0], on);
usleep_range(on ? 10000 : 5000, on ? 11000 : 6000);
}
if (res->lcd_power[1]) {
gpiod_set_value_cansleep(res->lcd_power[1], on);
usleep_range(on ? 10000 : 5000, on ? 11000 : 6000);
}

return 0;
}

static int exynos_panel_parse_dt(struct exynos_panel_device *panel)
{
	int ret = 0;

	if (IS_ERR_OR_NULL(panel->dev->of_node)) {
		DPU_ERR_PANEL("no device tree information of exynos panel\n");
		return -EINVAL;
	}

	panel->id = of_alias_get_id(panel->dev->of_node, "panel");
	DPU_INFO_PANEL("panel-%d parsing DT...\n", panel->id);

	ret = exynos_panel_parse_gpios(panel);
	if (ret)
		goto err;

	ret = exynos_panel_parse_regulators(panel);
	if (ret)
		goto err;

err:
	return ret;
}

static long exynos_panel_ioctl(struct v4l2_subdev *sd, unsigned int cmd, void *arg)
{
	struct exynos_panel_device *panel;
	int ret = 0;

	panel = container_of(sd, struct exynos_panel_device, sd);

	switch (cmd) {
	case EXYNOS_PANEL_IOC_REGISTER:
		ret = exynos_panel_register(panel, *(u32 *)arg);
		break;
	case EXYNOS_PANEL_IOC_POWERON:
		ret = exynos_panel_set_power(panel, true);
		break;
	case EXYNOS_PANEL_IOC_POWEROFF:
		ret = exynos_panel_set_power(panel, false);
		break;
	case EXYNOS_PANEL_IOC_RESET:
		ret = exynos_panel_reset(panel);
		break;
	case EXYNOS_PANEL_IOC_DISPLAYON:
		call_panel_ops(panel, displayon, panel);
		break;
	case EXYNOS_PANEL_IOC_SUSPEND:
		call_panel_ops(panel, suspend, panel);
		break;
	case EXYNOS_PANEL_IOC_MRES:
		call_panel_ops(panel, mres, panel, *(int *)arg);
		break;
	case EXYNOS_PANEL_IOC_DOZE:
		call_panel_ops(panel, doze, panel);
		break;
	case EXYNOS_PANEL_IOC_DOZE_SUSPEND:
		call_panel_ops(panel, doze_suspend, panel);
		break;
	case EXYNOS_PANEL_IOC_DUMP:
		call_panel_ops(panel, dump, panel);
		break;
	case EXYNOS_PANEL_IOC_READ_STATE:
		ret = call_panel_ops(panel, read_state, panel);
		break;
	case EXYNOS_PANEL_IOC_SET_LIGHT:
		call_panel_ops(panel, set_light, panel, *(int *)arg);
		break;
	case EXYNOS_PANEL_IOC_SET_VREFRESH:
		call_panel_ops(panel, set_vrefresh, panel, (struct vrr_config_data*)arg);
		break;
	default:
		DPU_ERR_PANEL("not supported ioctl by panel driver\n");
		ret = -EINVAL;
		break;
	}

	return ret;
}

static const struct v4l2_subdev_core_ops exynos_panel_sd_core_ops = {
	.ioctl = exynos_panel_ioctl,
};

static const struct v4l2_subdev_ops exynos_panel_subdev_ops = {
	.core = &exynos_panel_sd_core_ops,
};

static void exynos_panel_init_subdev(struct exynos_panel_device *panel)
{
	struct v4l2_subdev *sd = &panel->sd;

	v4l2_subdev_init(sd, &exynos_panel_subdev_ops);
	sd->owner = THIS_MODULE;
	sd->grp_id = panel->id;
	snprintf(sd->name, sizeof(sd->name), "%s.%d", "panel-sd", panel->id);
	v4l2_set_subdevdata(sd, panel);
	DPU_INFO_PANEL("%s: panel sd name(%s)\n", __func__, sd->name);
}

static ssize_t panel_cabc_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	ssize_t count = 0;
	int ret = 0;
	struct exynos_panel_device *panel = dev_get_drvdata(dev);

	ret = call_panel_ops(panel, set_cabc_mode,
				panel, POWER_MODE_READ);

	count = snprintf(buf, PAGE_SIZE, "power_mode = %d, ret = %d\n",
			panel->power_mode, ret);

	return count;
}

static ssize_t panel_cabc_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int ret;
	unsigned int value = 0;
	struct exynos_panel_device *panel = dev_get_drvdata(dev);

	ret = kstrtouint(buf, 0, &value);
	if (ret < 0)
		return ret;

	panel->power_mode = value;

	DPU_INFO_PANEL("%s: %d\n", __func__, value);

	call_panel_ops(panel, set_cabc_mode,
			panel, panel->power_mode);

	return count;
}

static DEVICE_ATTR(cabc_mode, 0660, panel_cabc_mode_show,
			panel_cabc_mode_store);

static int exynos_panel_probe(struct platform_device *pdev)
{
	struct exynos_panel_device *panel;
	int ret = 0;
	char name[16];

	DPU_DEBUG_PANEL("%s +\n", __func__);

	panel = devm_kzalloc(&pdev->dev, sizeof(struct exynos_panel_device),
			GFP_KERNEL);
	if (IS_ERR_OR_NULL(panel)) {
		DPU_ERR_PANEL("failed to allocate panel structure\n");
		ret = -ENOMEM;
		goto err;
	}

	panel->dev = &pdev->dev;

	mutex_init(&panel->ops_lock);

	if (IS_ENABLED(CONFIG_EXYNOS_DECON_LCD_CABC))
		panel->cabc_enabled = true;
	else
		panel->cabc_enabled = false;

	if (panel->cabc_enabled) {
		ret = device_create_file(panel->dev, &dev_attr_cabc_mode);
		if (ret) {
			DPU_ERR_PANEL("failed to create cabc sysfs\n");
			goto err;
		}

		panel->power_mode = POWER_SAVE_OFF;
	}

	ret = exynos_panel_parse_dt(panel);
	if (ret) {
		goto err_dev_file;
	}

	snprintf(name, sizeof(name), "panel_%d", panel->id);
	panel->bl = devm_backlight_device_register(panel->dev, name, NULL,
			panel, &exynos_backlight_ops, NULL);
	if (IS_ERR(panel->bl)) {
		DPU_ERR_PANEL("failed to register backlight device\n");
		ret = PTR_ERR(panel->bl);
		goto err_dev_file;
	}

	panel_drvdata[panel->id] = panel;

	exynos_panel_list_up();
	exynos_panel_find_id(panel);

	exynos_panel_init_subdev(panel);
	platform_set_drvdata(pdev, panel);

	DPU_DEBUG_PANEL("%s -\n", __func__);
	return ret;

err_dev_file:
	device_remove_file(panel->dev, &dev_attr_cabc_mode);

err:
	DPU_DEBUG_PANEL("%s -\n", __func__);
	return ret;
}

static void exynos_panel_shutdown(struct platform_device *pdev)
{
	struct exynos_panel_device *panel = platform_get_drvdata(pdev);

	backlight_device_unregister(panel->bl);
}

static struct platform_driver exynos_panel_driver = {
	.probe		= exynos_panel_probe,
	.shutdown	= exynos_panel_shutdown,
	.driver		= {
		.name		= "exynos-panel",
		.of_match_table	= of_match_ptr(exynos_panel_of_match),
		.suppress_bind_attrs = true,
	},
};

static int __init exynos_panel_init(void)
{
	int ret = platform_driver_register(&exynos_panel_driver);
	if (ret)
		pr_err("exynos_panel_driver register failed\n");

	return ret;
}
device_initcall(exynos_panel_init);

static void __exit exynos_panel_exit(void)
{
	platform_driver_unregister(&exynos_panel_driver);
}
module_exit(exynos_panel_exit);

MODULE_DESCRIPTION("Exynos Common Panel Driver");
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Jiun Yu <jiun.yu@samsung.com>");
