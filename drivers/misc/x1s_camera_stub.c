// SPDX-License-Identifier: GPL-2.0
/*
 * shortcut: the camera stack is not ported yet. The Samsung camera HAL reads the
 * sensor IDs from /sys/class/camera and segfaults when they are missing, which
 * makes apexd revert and reboot. Expose the x1s IDs (4.19 x1s_camera.dtsi) until
 * the real is-sysfs comes with the camera driver.
 */
#include <linux/device.h>
#include <linux/err.h>
#include <linux/init.h>

#define SENSORID_ATTR(_name, _id)					\
static ssize_t _name##_show(struct device *dev,				\
			    struct device_attribute *attr, char *buf)	\
{									\
	return sysfs_emit(buf, "%d\n", _id);				\
}									\
static DEVICE_ATTR_RO(_name)

SENSORID_ATTR(rear_sensorid, 52);	/* 2LD */
SENSORID_ATTR(rear2_sensorid, 54);	/* GW2 */
SENSORID_ATTR(rear3_sensorid, 53);	/* 2LA */
SENSORID_ATTR(front_sensorid, 38);	/* 3J1 */

static struct attribute *rear_attrs[] = {
	&dev_attr_rear_sensorid.attr,
	&dev_attr_rear2_sensorid.attr,
	&dev_attr_rear3_sensorid.attr,
	NULL,
};
ATTRIBUTE_GROUPS(rear);

static struct attribute *front_attrs[] = {
	&dev_attr_front_sensorid.attr,
	NULL,
};
ATTRIBUTE_GROUPS(front);

static const struct class camera_class = { .name = "camera" };

static int __init x1s_camera_stub_init(void)
{
	struct device *dev;
	int ret = class_register(&camera_class);

	if (ret)
		return ret;
	dev = device_create_with_groups(&camera_class, NULL, 0, NULL, rear_groups, "rear");
	if (IS_ERR(dev))
		return PTR_ERR(dev);
	dev = device_create_with_groups(&camera_class, NULL, 0, NULL, front_groups, "front");
	return PTR_ERR_OR_ZERO(dev);
}
late_initcall(x1s_camera_stub_init);
