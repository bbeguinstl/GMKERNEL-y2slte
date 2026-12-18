// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Samsung Exynos secure UFS RPMB transport.
 *
 * The shared request protocol is from Samsung's downstream scsi_srpmb
 * driver. Copyright (C) 2016 Samsung Electronics Co., Ltd.
 */

#include <linux/arm-smccc.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeup.h>
#include <linux/rpmb.h>
#include <linux/slab.h>
#include <linux/suspend.h>
#include <linux/unaligned.h>
#include <scsi/scsi_eh.h>
#include <ufs/ufshcd.h>

#include "ufshcd-priv.h"

#define SMC_SRPMB_WSM			0x82003811
#define SRPMB_FRAME_SIZE		sizeof(struct rpmb_frame)
#define SRPMB_FRAME_TYPE		offsetof(struct rpmb_frame, req_resp)
#define SRPMB_CMD_SECURITY_IN		7
#define SRPMB_CMD_SECURITY_OUT		8
#define SRPMB_MAX_DATA			(64 * SRPMB_FRAME_SIZE)
#define SRPMB_SECURITY_PROTOCOL		0xec
#define SRPMB_SECURITY_REGION		0x0001

enum srpmb_request_type {
	SRPMB_GET_COUNTER = 1,
	SRPMB_WRITE = 2,
	SRPMB_READ = 3,
};

enum srpmb_status {
	SRPMB_COUNTER_LENGTH_ERROR = 0x601,
	SRPMB_COUNTER_OUT_ERROR = 0x602,
	SRPMB_COUNTER_IN_ERROR = 0x603,
	SRPMB_WRITE_LENGTH_ERROR = 0x604,
	SRPMB_WRITE_OUT_ERROR = 0x605,
	SRPMB_WRITE_RESULT_OUT_ERROR = 0x606,
	SRPMB_WRITE_IN_ERROR = 0x607,
	SRPMB_READ_LENGTH_ERROR = 0x608,
	SRPMB_READ_OUT_ERROR = 0x609,
	SRPMB_READ_IN_ERROR = 0x60a,
	SRPMB_INVALID_REQUEST = 0x60b,
	SRPMB_SUSPENDED = 0x60c,
	SRPMB_COMPLETE = 0xbaba,
	SRPMB_BUSY = 0xdcdc,
};

struct srpmb_request {
	u32 cmd;
	u32 status;
	u32 type;
	u32 data_len;
	u32 inlen;
	u32 outlen;
	u8 data[];
};

static_assert(SRPMB_FRAME_SIZE == 512);
static_assert(SRPMB_FRAME_TYPE == 510);
static_assert(offsetof(struct srpmb_request, status) == 4);
static_assert(offsetof(struct srpmb_request, data) == 24);

#define SRPMB_SHARED_SIZE	(sizeof(struct srpmb_request) + SRPMB_MAX_DATA)

struct ufs_srpmb {
	struct device *dev;
	struct scsi_device *sdev;
	struct srpmb_request *request;
	struct wakeup_source *wakeup;
	struct notifier_block pm_notifier;
	spinlock_t lock;
	int irq;
	bool suspended;
	u8 *buffer;
};

static DEFINE_MUTEX(srpmb_registration_lock);
/* Samsung firmware has no unregister operation for this DMA buffer. */
static struct srpmb_request *srpmb_registered_request;

static void srpmb_publish_status(struct ufs_srpmb *ctx, u32 status)
{
	dma_wmb();
	WRITE_ONCE(ctx->request->status, status);
}

static int srpmb_submit(struct ufs_srpmb *ctx, size_t len, bool send)
{
	struct scsi_failure failure_defs[] = {
		{
			.result = SAM_STAT_CHECK_CONDITION,
			.sense = UNIT_ATTENTION,
			.asc = SCMD_FAILURE_ASC_ANY,
			.allowed = 1,
		},
		{},
	};
	struct scsi_failures failures = {
		.failure_definitions = failure_defs,
	};
	int residual = 0;
	const struct scsi_exec_args args = {
		.failures = &failures,
		.resid = &residual,
	};
	u8 cdb[12] = {};
	int ret;

	WRITE_ONCE(ctx->request->cmd,
		   send ? SRPMB_CMD_SECURITY_OUT : SRPMB_CMD_SECURITY_IN);
	if (send)
		WRITE_ONCE(ctx->request->outlen, len);
	else
		WRITE_ONCE(ctx->request->inlen, len);

	cdb[0] = send ? SECURITY_PROTOCOL_OUT : SECURITY_PROTOCOL_IN;
	cdb[1] = SRPMB_SECURITY_PROTOCOL;
	put_unaligned_be16(SRPMB_SECURITY_REGION, &cdb[2]);
	put_unaligned_be32(len, &cdb[6]);

	ret = scsi_execute_cmd(ctx->sdev, cdb,
			       send ? REQ_OP_DRV_OUT : REQ_OP_DRV_IN,
			       ctx->buffer, len, 30 * HZ, 0, &args);
	if (!ret && residual)
		ret = -EIO;
	if (ret)
		dev_warn_ratelimited(ctx->dev, "RPMB %s failed: %d\n",
				     send ? "request" : "response", ret);
	return ret;
}

static u32 srpmb_transfer(struct ufs_srpmb *ctx, u32 type, u32 len)
{
	u32 out_error, in_error;
	size_t out_len = SRPMB_FRAME_SIZE;
	size_t in_len = SRPMB_FRAME_SIZE;
	u16 frame_type;
	u32 status;

	switch (type) {
	case SRPMB_GET_COUNTER:
		if (len != SRPMB_FRAME_SIZE)
			return SRPMB_COUNTER_LENGTH_ERROR;
		frame_type = RPMB_GET_WRITE_COUNTER;
		out_error = SRPMB_COUNTER_OUT_ERROR;
		in_error = SRPMB_COUNTER_IN_ERROR;
		break;
	case SRPMB_WRITE:
		if (!len || len > SRPMB_MAX_DATA || len % SRPMB_FRAME_SIZE)
			return SRPMB_WRITE_LENGTH_ERROR;
		frame_type = RPMB_WRITE_DATA;
		out_len = len;
		out_error = SRPMB_WRITE_OUT_ERROR;
		in_error = SRPMB_WRITE_IN_ERROR;
		break;
	case SRPMB_READ:
		if (!len || len > SRPMB_MAX_DATA || len % SRPMB_FRAME_SIZE)
			return SRPMB_READ_LENGTH_ERROR;
		frame_type = RPMB_READ_DATA;
		in_len = len;
		out_error = SRPMB_READ_OUT_ERROR;
		in_error = SRPMB_READ_IN_ERROR;
		break;
	default:
		return SRPMB_INVALID_REQUEST;
	}

	memcpy(ctx->buffer, ctx->request->data, out_len);
	for (size_t off = 0; off < out_len; off += SRPMB_FRAME_SIZE) {
		if (get_unaligned_be16(ctx->buffer + off + SRPMB_FRAME_TYPE) != frame_type)
			return SRPMB_INVALID_REQUEST;
	}

	if (!scsi_block_when_processing_errors(ctx->sdev) ||
	    scsi_autopm_get_device(ctx->sdev))
		return out_error;

	status = out_error;
	if (srpmb_submit(ctx, out_len, true))
		goto put_device;

	memset(ctx->request->data, 0, len);
	memset(ctx->buffer, 0, in_len);
	if (type == SRPMB_WRITE) {
		status = SRPMB_WRITE_RESULT_OUT_ERROR;
		put_unaligned_be16(RPMB_RESULT_READ, ctx->buffer + SRPMB_FRAME_TYPE);
		if (srpmb_submit(ctx, SRPMB_FRAME_SIZE, true))
			goto put_device;
		memset(ctx->buffer, 0, in_len);
	}

	status = in_error;
	if (!srpmb_submit(ctx, in_len, false)) {
		memcpy(ctx->request->data, ctx->buffer, in_len);
		status = SRPMB_COMPLETE;
	}

put_device:
	scsi_autopm_put_device(ctx->sdev);
	return status;
}

static irqreturn_t srpmb_irq(int irq, void *data)
{
	struct ufs_srpmb *ctx = data;
	unsigned long flags;
	irqreturn_t result = IRQ_HANDLED;

	spin_lock_irqsave(&ctx->lock, flags);
	if (ctx->suspended) {
		srpmb_publish_status(ctx, SRPMB_SUSPENDED);
	} else {
		srpmb_publish_status(ctx, SRPMB_BUSY);
		__pm_stay_awake(ctx->wakeup);
		result = IRQ_WAKE_THREAD;
	}
	spin_unlock_irqrestore(&ctx->lock, flags);

	return result;
}

static irqreturn_t srpmb_thread(int irq, void *data)
{
	struct ufs_srpmb *ctx = data;
	u32 status, type, len;

	dma_rmb();
	type = READ_ONCE(ctx->request->type);
	len = READ_ONCE(ctx->request->data_len);
	status = srpmb_transfer(ctx, type, len);
	memzero_explicit(ctx->buffer, SRPMB_MAX_DATA);
	srpmb_publish_status(ctx, status);
	__pm_relax(ctx->wakeup);

	return IRQ_HANDLED;
}

static int srpmb_suspend(struct notifier_block *nb, unsigned long event, void *unused)
{
	struct ufs_srpmb *ctx = container_of(nb, struct ufs_srpmb, pm_notifier);
	unsigned long flags;

	switch (event) {
	case PM_HIBERNATION_PREPARE:
	case PM_SUSPEND_PREPARE:
	case PM_RESTORE_PREPARE:
		spin_lock_irqsave(&ctx->lock, flags);
		ctx->suspended = true;
		spin_unlock_irqrestore(&ctx->lock, flags);
		synchronize_irq(ctx->irq);
		srpmb_publish_status(ctx, SRPMB_SUSPENDED);
		break;
	case PM_POST_HIBERNATION:
	case PM_POST_SUSPEND:
	case PM_POST_RESTORE:
		spin_lock_irqsave(&ctx->lock, flags);
		srpmb_publish_status(ctx, 0);
		ctx->suspended = false;
		spin_unlock_irqrestore(&ctx->lock, flags);
		break;
	}

	return NOTIFY_OK;
}

static int srpmb_register(struct ufs_hba *hba, struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct arm_smccc_res res;
	struct irq_data *irq_data;
	struct ufs_srpmb *ctx;
	dma_addr_t dma_addr;
	int ret;

	if (!hba->ufs_rpmb_wlun)
		return -ENODEV;

	ctx = devm_kzalloc(hba->dev, sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	ctx->buffer = devm_kmalloc(hba->dev, SRPMB_MAX_DATA, GFP_KERNEL);
	if (!ctx->buffer)
		return -ENOMEM;

	ctx->irq = platform_get_irq(pdev, 0);
	if (ctx->irq < 0)
		return ctx->irq;

	irq_data = irq_get_irq_data(ctx->irq);
	if (!irq_data)
		return -EINVAL;

	/* The stock SMCCC function ID uses the SMC32 convention. */
	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(32));
	if (ret)
		return ret;

	ctx->dev = dev;
	ctx->sdev = hba->ufs_rpmb_wlun;
	ret = scsi_device_get(ctx->sdev);
	if (ret)
		return ret;

	ctx->request = dma_alloc_coherent(dev, SRPMB_SHARED_SIZE, &dma_addr, GFP_KERNEL);
	if (!ctx->request) {
		ret = -ENOMEM;
		goto put_sdev;
	}

	ctx->wakeup = wakeup_source_register(dev, "ufs-srpmb");
	if (!ctx->wakeup) {
		ret = -ENOMEM;
		goto free_dma;
	}

	spin_lock_init(&ctx->lock);
	ctx->pm_notifier.notifier_call = srpmb_suspend;

	/* Match the IRQ trigger requested by the Samsung downstream driver. */
	ret = request_threaded_irq(ctx->irq, srpmb_irq, srpmb_thread,
				   IRQF_TRIGGER_RISING | IRQF_ONESHOT,
				   "exynos-ufs-srpmb", ctx);
	if (ret)
		goto unregister_wakeup;

	ret = register_pm_notifier(&ctx->pm_notifier);
	if (ret)
		goto release_irq;

	dma_wmb();
	arm_smccc_smc(SMC_SRPMB_WSM, dma_addr, irqd_to_hwirq(irq_data),
		      0, 0, 0, 0, 0, &res);
	if (res.a0) {
		dev_err(dev, "Secure RPMB registration failed: %#lx\n", res.a0);
		ret = -EIO;
		goto unregister_pm;
	}

	hba->srpmb = ctx;
	srpmb_registered_request = ctx->request;
	dev_info(dev, "Samsung secure RPMB transport registered\n");
	return 0;

unregister_pm:
	unregister_pm_notifier(&ctx->pm_notifier);
release_irq:
	free_irq(ctx->irq, ctx);
unregister_wakeup:
	wakeup_source_unregister(ctx->wakeup);
free_dma:
	dma_free_coherent(dev, SRPMB_SHARED_SIZE, ctx->request, dma_addr);
put_sdev:
	scsi_device_put(ctx->sdev);
	return ret;
}

/* True means the board reserves this RPMB LUN for Samsung firmware. */
bool ufs_srpmb_probe(struct ufs_hba *hba)
{
	struct platform_device *pdev;
	struct device_node *node;
	int ret = -ENODEV;

	if (!of_property_present(hba->dev->of_node, "samsung,srpmb"))
		return false;

	node = of_parse_phandle(hba->dev->of_node, "samsung,srpmb", 0);
	if (!node)
		goto report_error;

	if (!of_device_is_compatible(node, "samsung,ufs-srpmb") ||
	    !of_device_is_available(node)) {
		of_node_put(node);
		goto report_error;
	}

	pdev = of_find_device_by_node(node);
	of_node_put(node);
	if (!pdev)
		goto report_error;

	mutex_lock(&srpmb_registration_lock);
	ret = srpmb_registered_request ? -EBUSY : srpmb_register(hba, pdev);
	mutex_unlock(&srpmb_registration_lock);
	if (!ret)
		return true;

	platform_device_put(pdev);
report_error:
	dev_err(hba->dev, "Samsung secure RPMB unavailable: %d\n", ret);
	return true;
}

void ufs_srpmb_remove(struct ufs_hba *hba)
{
	struct ufs_srpmb *ctx = hba->srpmb;

	if (!ctx)
		return;

	unregister_pm_notifier(&ctx->pm_notifier);
	free_irq(ctx->irq, ctx);
	srpmb_publish_status(ctx, SRPMB_SUSPENDED);
	wakeup_source_unregister(ctx->wakeup);
	scsi_device_put(ctx->sdev);
	hba->srpmb = NULL;
	/* Retain the DMA mapping and platform device reference until reboot. */
}
