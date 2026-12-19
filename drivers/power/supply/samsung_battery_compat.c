// SPDX-License-Identifier: GPL-2.0
/*
 * Power supplies under the sysfs path Samsung's One UI expects.
 *
 * The vendor sepolicy labels /sys/devices/platform/samsung_mobile_device/
 * samsung_mobile_device:battery/power_supply as sysfs_battery, the path of the
 * stock sec-battery driver. The mainline fuel gauge, charger and USB-C drivers
 * sit elsewhere (plain sysfs), so the health HAL cannot read them and Android
 * sees no battery. This driver is probed from that DT node and registers
 * "battery", "usb", "ac", "wireless" and "otg", forwarding to the real supplies.
 */

#include <linux/math64.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>

#define FG_NAME		"max170xx_battery"
#define CHG_NAME	"max77705-charger"
#define USBC_NAME	"max77705-usbc"
#define WLS_NAME	"max77705-wireless"

static int get(const char *name, enum power_supply_property psp,
	       union power_supply_propval *val)
{
	struct power_supply *psy = power_supply_get_by_name(name);
	int ret;

	if (!psy)
		return -EAGAIN;
	ret = power_supply_get_property(psy, psp, val);
	power_supply_put(psy);
	return ret;
}

static bool online(const char *name)
{
	union power_supply_propval val = {};

	return !get(name, POWER_SUPPLY_PROP_ONLINE, &val) && val.intval;
}

/* "usb" for a computer's port, "ac" for any charger (as sec-battery reports them) */
static bool usb_is_sdp(void)
{
	union power_supply_propval val = {};

	return !get(USBC_NAME, POWER_SUPPLY_PROP_USB_TYPE, &val) &&
	       val.intval == POWER_SUPPLY_USB_TYPE_SDP;
}

/* sec-battery's SEC_BATTERY_CABLE_* values, read by One UI from battery/online */
enum { CABLE_NONE = 1, CABLE_TA = 3, CABLE_USB = 4, CABLE_USB_CDP = 5, CABLE_PDIC = 19 };

static int cable_type(void)
{
	union power_supply_propval val = {};

	if (online(WLS_NAME))
		return 10;	/* SEC_BATTERY_CABLE_WIRELESS */
	if (!online(USBC_NAME) || get(USBC_NAME, POWER_SUPPLY_PROP_USB_TYPE, &val))
		return CABLE_NONE;
	switch (val.intval) {
	case POWER_SUPPLY_USB_TYPE_SDP:
		return CABLE_USB;
	case POWER_SUPPLY_USB_TYPE_CDP:
		return CABLE_USB_CDP;
	case POWER_SUPPLY_USB_TYPE_PD:
	case POWER_SUPPLY_USB_TYPE_PD_PPS:
		return CABLE_PDIC;
	default:
		return CABLE_TA;
	}
}

/* negotiated input power in mW (USB-C voltage_max x current_max) */
static int input_mw(void)
{
	union power_supply_propval v = {}, i = {};

	if (!online(USBC_NAME) || get(USBC_NAME, POWER_SUPPLY_PROP_VOLTAGE_MAX, &v) ||
	    get(USBC_NAME, POWER_SUPPLY_PROP_CURRENT_MAX, &i))
		return 0;
	return div_u64((u64)v.intval * i.intval, 1000000000);
}

/* sec-battery hv_charger_status: 0 normal, 1 AFC 9 V/15 W, 2 20 W, 3 SFC 25 W, 4 SFC 45 W */
static int hv_status(void)
{
	int mw = input_mw();

	if (mw >= 40000)
		return 4;
	if (mw >= 24500)
		return 3;
	if (mw >= 20000)
		return 2;
	return mw >= 12000;
}

static ssize_t hv_charger_status_show(struct device *dev, struct device_attribute *attr,
				      char *buf)
{
	return sysfs_emit(buf, "%d\n", hv_status());
}
static DEVICE_ATTR_RO(hv_charger_status);

static struct attribute *battery_attrs[] = {
	&dev_attr_hv_charger_status.attr,
	NULL
};
ATTRIBUTE_GROUPS(battery);

/*
 * The fuel gauge driver has no time to full on the MAX77705 (stock's sec-battery
 * computes it too): charge missing over the average charge current.
 * shortcut: linear, ignores the CV tail (stock's fuelgauge,cv_data); add it
 * if the estimate runs short near full.
 */
static int time_to_full(union power_supply_propval *val)
{
	union power_supply_propval full = {}, now = {}, cur = {};

	if (cable_type() == CABLE_NONE || get(FG_NAME, POWER_SUPPLY_PROP_CHARGE_FULL, &full) ||
	    get(FG_NAME, POWER_SUPPLY_PROP_CHARGE_NOW, &now) ||
	    get(FG_NAME, POWER_SUPPLY_PROP_CURRENT_AVG, &cur) || cur.intval <= 0)
		return -ENODATA;
	val->intval = div_s64((s64)max(full.intval - now.intval, 0) * 3600, cur.intval);
	return 0;
}

static int battery_get(struct power_supply *psy, enum power_supply_property psp,
		       union power_supply_propval *val)
{
	int ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
		/* as sec-battery: charging whenever an input is there, until full */
		ret = get(CHG_NAME, psp, val);
		if (!ret && val->intval != POWER_SUPPLY_STATUS_FULL)
			val->intval = cable_type() == CABLE_NONE ? POWER_SUPPLY_STATUS_DISCHARGING :
								   POWER_SUPPLY_STATUS_CHARGING;
		return ret;
	case POWER_SUPPLY_PROP_CHARGE_TYPE:
		ret = get(CHG_NAME, psp, val);
		if (!ret && val->intval != POWER_SUPPLY_CHARGE_TYPE_NONE && hv_status())
			val->intval = POWER_SUPPLY_CHARGE_TYPE_FAST;
		return ret;
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = cable_type();
		return 0;
	case POWER_SUPPLY_PROP_TIME_TO_FULL_NOW:
		return time_to_full(val);
	case POWER_SUPPLY_PROP_TECHNOLOGY:
		val->intval = POWER_SUPPLY_TECHNOLOGY_LION;
		return 0;
	default:
		return get(FG_NAME, psp, val);
	}
}

static int usb_get(struct power_supply *psy, enum power_supply_property psp,
		   union power_supply_propval *val)
{
	if (psp != POWER_SUPPLY_PROP_ONLINE)
		return get(USBC_NAME, psp, val);
	val->intval = online(USBC_NAME) && usb_is_sdp();
	return 0;
}

static int ac_get(struct power_supply *psy, enum power_supply_property psp,
		  union power_supply_propval *val)
{
	if (psp != POWER_SUPPLY_PROP_ONLINE)
		return get(USBC_NAME, psp, val);
	val->intval = online(USBC_NAME) && !usb_is_sdp();
	return 0;
}

static int wireless_get(struct power_supply *psy, enum power_supply_property psp,
			union power_supply_propval *val)
{
	val->intval = online(WLS_NAME);
	return 0;
}

static int otg_get(struct power_supply *psy, enum power_supply_property psp,
		   union power_supply_propval *val)
{
	val->intval = 0;	/* shortcut: no OTG/source role yet */
	return 0;
}

static void changed(struct power_supply *psy)
{
	power_supply_changed(psy);
}

static const enum power_supply_property battery_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_CHARGE_TYPE,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_CYCLE_COUNT,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_AVG,
	POWER_SUPPLY_PROP_VOLTAGE_OCV,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_CURRENT_AVG,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_CHARGE_FULL,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_NOW,
	POWER_SUPPLY_PROP_CHARGE_COUNTER,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_TIME_TO_EMPTY_NOW,
	POWER_SUPPLY_PROP_TIME_TO_FULL_NOW,
};

static const enum power_supply_property usb_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_VOLTAGE_MAX,
	POWER_SUPPLY_PROP_CURRENT_MAX,
};

static const enum power_supply_property online_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
};

static const struct power_supply_desc descs[] = {
	{ .name = "battery", .type = POWER_SUPPLY_TYPE_BATTERY,
	  .properties = battery_props, .num_properties = ARRAY_SIZE(battery_props),
	  .get_property = battery_get, .external_power_changed = changed },
	{ .name = "usb", .type = POWER_SUPPLY_TYPE_USB,
	  .properties = usb_props, .num_properties = ARRAY_SIZE(usb_props),
	  .get_property = usb_get, .external_power_changed = changed },
	{ .name = "ac", .type = POWER_SUPPLY_TYPE_MAINS,
	  .properties = usb_props, .num_properties = ARRAY_SIZE(usb_props),
	  .get_property = ac_get, .external_power_changed = changed },
	{ .name = "wireless", .type = POWER_SUPPLY_TYPE_WIRELESS,
	  .properties = online_props, .num_properties = ARRAY_SIZE(online_props),
	  .get_property = wireless_get, .external_power_changed = changed },
	{ .name = "otg", .type = POWER_SUPPLY_TYPE_USB,
	  .properties = online_props, .num_properties = ARRAY_SIZE(online_props),
	  .get_property = otg_get },
};

static int samsung_battery_compat_probe(struct platform_device *pdev)
{
	/* the DT node's power-supplies (the real ones) trigger external_power_changed */
	struct power_supply_config cfg = { .fwnode = dev_fwnode(&pdev->dev) };
	struct power_supply *fg = power_supply_get_by_name(FG_NAME);
	struct power_supply *chg = power_supply_get_by_name(CHG_NAME);
	int i;

	if (fg)
		power_supply_put(fg);
	if (chg)
		power_supply_put(chg);
	/* the real supplies must exist first, or the first reads all fail */
	if (!fg || !chg)
		return -EPROBE_DEFER;

	for (i = 0; i < ARRAY_SIZE(descs); i++) {
		struct power_supply *psy;

		/* sec-battery's extra attributes, on "battery" only */
		cfg.attr_grp = descs[i].type == POWER_SUPPLY_TYPE_BATTERY ? battery_groups : NULL;
		psy = devm_power_supply_register(&pdev->dev, &descs[i], &cfg);

		if (IS_ERR(psy))
			return dev_err_probe(&pdev->dev, PTR_ERR(psy), "%s\n", descs[i].name);
	}
	return 0;
}

static const struct of_device_id samsung_battery_compat_of_match[] = {
	{ .compatible = "samsung,battery-compat" },
	{ }
};
MODULE_DEVICE_TABLE(of, samsung_battery_compat_of_match);

static struct platform_driver samsung_battery_compat_driver = {
	.probe = samsung_battery_compat_probe,
	.driver = {
		.name = "samsung-battery-compat",
		.of_match_table = samsung_battery_compat_of_match,
	},
};
module_platform_driver(samsung_battery_compat_driver);

MODULE_DESCRIPTION("Power supplies at the sysfs path of Samsung's sec-battery");
MODULE_LICENSE("GPL");
