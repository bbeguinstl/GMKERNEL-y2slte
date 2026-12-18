/*
 * Copyright (C) 2012-2019, Samsung Electronics Co., Ltd.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/device.h>
#include <linux/arm-smccc.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/platform_device.h>

#include "tzdev_internal.h"
#include "core/log.h"

static struct platform_device *tzdev_pdev;

static int tzdev_probe(struct platform_device *pdev)
{
	int ret;

	(void) pdev;

	ret = tzdev_run_init_sequence();
	if (ret) {
		log_error(tzdev_platform, "tzdev initialization failed, error=%d.\n", ret);
		return ret;
	}

	log_info(tzdev_platform, "tzdev initialization done.\n");

	return 0;
}

static void tzdev_shutdown(struct platform_device *pdev)
{
	(void) pdev;

	tzdev_run_fini_sequence();

	log_info(tzdev_platform, "tzdev finalization done.\n");
}

struct platform_driver tzdev_pdrv = {
	.probe = tzdev_probe,
	.shutdown = tzdev_shutdown,

	.driver = {
		.name = "tzdev",
		.owner = THIS_MODULE,
	},
};

int tzdev_platform_register(void)
{
	int ret;

	ret = platform_driver_register(&tzdev_pdrv);
	if (ret) {
		log_error(tzdev_platform, "failed to register tzdev platform driver, error=%d\n", ret);
		return ret;
	}

	tzdev_pdev = platform_device_register_resndata(NULL, "tzdev", -1, NULL, 0, NULL, 0);
	if (IS_ERR(tzdev_pdev)) {
		ret = PTR_ERR(tzdev_pdev);
		log_error(tzdev_platform, "failed to register tzdev platform device, error=%d\n", ret);
		return ret;
	}

	return 0;
}

void tzdev_platform_unregister(void)
{
	platform_driver_unregister(&tzdev_pdrv);
}

int tzdev_platform_smc_call(struct tzdev_smc_data *data)
{
	struct arm_smccc_res result;

	arm_smccc_smc(data->args[0] | TZDEV_SMC_MAGIC,
		      data->args[1], data->args[2], data->args[3],
		      data->args[4], data->args[5], data->args[6], 0, &result);
	data->args[0] = result.a0;
	data->args[1] = result.a1;
	data->args[2] = result.a2;
	data->args[3] = result.a3;

	return 0;
}

void *tzdev_platform_open(void)
{
	return NULL;
}

void tzdev_platform_release(void *data)
{
	return;
}

long tzdev_platform_ioctl(void *data, unsigned int cmd, unsigned long arg)
{
	(void) data;
	(void) cmd;
	(void) arg;

	return -ENOTTY;
}
