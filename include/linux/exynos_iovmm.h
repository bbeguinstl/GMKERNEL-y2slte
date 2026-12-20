/* SPDX-License-Identifier: GPL-2.0 */
/* The bits of the vendor IOVMM API the ABOX driver uses, on mainline IOMMU. */
#ifndef _LINUX_EXYNOS_IOVMM_H
#define _LINUX_EXYNOS_IOVMM_H
#include <linux/iommu.h>

static inline void iovmm_set_fault_handler(struct device *dev,
					   iommu_fault_handler_t handler,
					   void *token)
{
	struct iommu_domain *domain = iommu_get_domain_for_dev(dev);

	if (domain)
		iommu_set_fault_handler(domain, handler, token);
}
#endif
