// SPDX-License-Identifier: GPL-2.0
//
// Exynos Generic power domain support.
//
// Copyright (c) 2012 Samsung Electronics Co., Ltd.
//		http://www.samsung.com
//
// Implementation of Exynos specific power domain control which is used in
// conjunction with runtime-pm. Support for both device-tree and non-device-tree
// based power domain support is included.

#include <linux/arm-smccc.h>
#include <linux/io.h>
#include <linux/err.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/pm_domain.h>
#include <linux/delay.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/pm_runtime.h>

struct exynos_pm_domain_config {
	/* Value for LOCAL_PWR_CFG and STATUS fields for each domain */
	u32 local_pwr_cfg;
};

/*
 * Exynos specific wrapper around the generic power domain
 */
struct exynos_pm_domain {
	void __iomem *base;
	struct generic_pm_domain pd;
	u32 local_pwr_cfg;
	u32 tzpc_base;
};

/*
 * Some Exynos9820 domains (AUD, G3D, ...) have their TZPC registers reset
 * to secure-only when the domain powers down. The secure monitor saves and
 * restores them on request; without the restore, the first non-secure access
 * to the block faults.
 */
#define EXYNOS_SMC_PREPARE_PD_ONOFF	0x82000410
#define EXYNOS_PD_TZPC_SAVE		0
#define EXYNOS_PD_TZPC_RESTORE		1
#define EXYNOS_PD_TZPC_GROUP		2

/* bring-up switch: lets the power-on be tested with and without the SMC */
static bool tzpc_smc = true;
module_param(tzpc_smc, bool, 0644);

static int exynos_pd_tzpc(struct exynos_pm_domain *pd, unsigned long mode)
{
	struct arm_smccc_res res;

	if (!tzpc_smc) {
		pr_info("Power domain %s: TZPC SMC skipped\n", pd->pd.name);
		return 0;
	}

	pr_info("Power domain %s: TZPC %s SMC\n", pd->pd.name,
		mode == EXYNOS_PD_TZPC_SAVE ? "save" : "restore");
	arm_smccc_smc(EXYNOS_SMC_PREPARE_PD_ONOFF, mode, pd->tzpc_base,
		      EXYNOS_PD_TZPC_GROUP, 0, 0, 0, 0, &res);
	if (res.a0) {
		pr_err("Power domain %s TZPC %s failed: %ld\n", pd->pd.name,
		       mode == EXYNOS_PD_TZPC_SAVE ? "save" : "restore",
		       (long)res.a0);
		return -EIO;
	}

	return 0;
}

static int exynos_pd_power(struct generic_pm_domain *domain, bool power_on)
{
	struct exynos_pm_domain *pd;
	void __iomem *base;
	u32 timeout, pwr;
	char *op;

	pd = container_of(domain, struct exynos_pm_domain, pd);
	base = pd->base;

	if (!power_on && pd->tzpc_base) {
		int ret = exynos_pd_tzpc(pd, EXYNOS_PD_TZPC_SAVE);

		if (ret)
			return ret;
	}

	pwr = power_on ? pd->local_pwr_cfg : 0;
	writel_relaxed(pwr, base);

	/* Wait max 1ms, 20ms on 9820: AUD can take longer to power down */
	timeout = pd->local_pwr_cfg == 0x1 ? 200 : 10;

	while ((readl_relaxed(base + 0x4) & pd->local_pwr_cfg) != pwr) {
		if (!timeout) {
			op = (power_on) ? "enable" : "disable";
			pr_err("Power domain %s %s failed\n", domain->name, op);
			return -ETIMEDOUT;
		}
		timeout--;
		cpu_relax();
		usleep_range(80, 100);
	}

	if (power_on && pd->tzpc_base)
		return exynos_pd_tzpc(pd, EXYNOS_PD_TZPC_RESTORE);

	return 0;
}

static int exynos_pd_power_on(struct generic_pm_domain *domain)
{
	return exynos_pd_power(domain, true);
}

static int exynos_pd_power_off(struct generic_pm_domain *domain)
{
	return exynos_pd_power(domain, false);
}

static const struct exynos_pm_domain_config exynos4210_cfg = {
	.local_pwr_cfg		= 0x7,
};

static const struct exynos_pm_domain_config exynos5433_cfg = {
	.local_pwr_cfg		= 0xf,
};

static const struct exynos_pm_domain_config exynos9820_cfg = {
	.local_pwr_cfg		= 0x1,
};

static const struct of_device_id exynos_pm_domain_of_match[] = {
	{
		.compatible = "samsung,exynos4210-pd",
		.data = &exynos4210_cfg,
	}, {
		.compatible = "samsung,exynos5433-pd",
		.data = &exynos5433_cfg,
	}, {
		.compatible = "samsung,exynos9820-pd",
		.data = &exynos9820_cfg,
	}, {
		/* as on the 9820: one power bit, and the G3D's TZPC is restored by the secure monitor */
		.compatible = "samsung,exynos990-pd",
		.data = &exynos9820_cfg,
	},
	{ },
};

static const char *exynos_get_domain_name(struct device *dev,
					  struct device_node *node)
{
	const char *name;

	if (of_property_read_string(node, "label", &name) < 0)
		name = kbasename(node->full_name);
	return devm_kstrdup_const(dev, name, GFP_KERNEL);
}

/*
 * Exynos 990 G3D: the vendor CAL (flexpmu embedded_g3d_on) starts PLL_G3D and
 * moves CMU_G3D's user mux onto it before the domain comes up; its power-off
 * undoes both. A stock kernel (TWRP) that idled the GPU leaves them off, and a
 * bare CONFIGURATION write then brings the G3D up half-configured (Mali
 * SHAREABILITY_FAULT storm on the first boot after recovery).
 */
static void exynos990_g3d_pre_on(struct exynos_pm_domain *pd)
{
	void __iomem *pll = ioremap(0x1a330000, 0x1000);
	void __iomem *cmu = ioremap(0x18400000, 0x1000);

	if (pll && cmu) {
		pr_info("%s: before on: PLL_CON0=%08x PLL_CON1=%08x MUX_USER=%08x OUT=%08x\n",
			pd->pd.name, readl(pll + 0x100), readl(pll + 0x104),
			readl(cmu + 0x600), readl(pd->base + 0x20));
		writel(0x30000003, pll + 0x104);
		writel(readl(pll + 0x100) | BIT(4), pll + 0x100);
		writel(readl(cmu + 0x600) | BIT(4), cmu + 0x600);
		writel(readl(pd->base + 0x20) | BIT(1), pd->base + 0x20);
		udelay(280);	/* the CAL's 0x118 us delay */
	}
	if (pll)
		iounmap(pll);
	if (cmu)
		iounmap(cmu);
}

/* debug (x1slte): G3D state at probe, printed again by the Mali fault dump */
int exynos990_g3d_initial_on = -1;
EXPORT_SYMBOL_GPL(exynos990_g3d_initial_on);

/* the CMU_G3D registers of the 4.19 CAL (cmucal-sfr.c); other offsets may abort */
static const u16 cmu_g3d_offs[] = { 0x1000,0x1800,0x1804,0x1808,0x2000,0x2004,0x2008,0x200c,0x2010,0x2014,0x2018,0x201c,0x2024,0x2028,0x202c,0x2030,0x2034,0x2038,0x203c,0x2040,0x2044,0x2048,0x204c,0x2050,0x2054,0x3000,0x3020,0x3024,0x3028,0x302c,0x3030,0x3034,0x3038,0x303c,0x3040,0x3044,0x3048,0x304c,0x3054,0x3058,0x305c,0x600,0x604,0x610,0x614,0x620,0x624,0x800,0x804 };

/*
 * Exynos 990: a stock kernel (TWRP) leaves the G3D domain on with PLL_G3D
 * stopped (PLL_CON1 = its off value). Running the GPU like that gave the Mali
 * SHAREABILITY_FAULT storm and the softlockup on the first boot after
 * recovery. Cycle the domain through the vendor CAL off/on sequences so it
 * always starts the same way; the CMU_G3D diff is kept as a log check.
 */
static void exynos990_g3d_restart(struct exynos_pm_domain *pd)
{
	void __iomem *cmu = ioremap(0x18400000, 0x4000);
	void __iomem *pll = ioremap(0x1a330000, 0x1000);
	u32 before[ARRAY_SIZE(cmu_g3d_offs)];
	int i;

	if (!cmu || !pll)
		goto out;
	for (i = 0; i < ARRAY_SIZE(cmu_g3d_offs); i++)
		before[i] = readl(cmu + cmu_g3d_offs[i]);
	pr_info("g3dcycle: off (PLL_CON0=%08x PLL_CON1=%08x OUT=%08x)\n",
		readl(pll + 0x100), readl(pll + 0x104), readl(pd->base + 0x20));
	exynos_pd_power_off(&pd->pd);
	/* the rest of the CAL's embedded_g3d_off */
	writel(readl(cmu + 0x600) & ~BIT(4), cmu + 0x600);
	writel(readl(pll + 0x100) & ~BIT(4), pll + 0x100);
	writel(0x10000001, pll + 0x104);
	udelay(100);
	exynos990_g3d_pre_on(pd);
	exynos_pd_power_on(&pd->pd);
	for (i = 0; i < ARRAY_SIZE(cmu_g3d_offs); i++) {
		u32 now = readl(cmu + cmu_g3d_offs[i]);

		if (now != before[i])
			pr_info("g3dcycle: CMU_G3D+%04x %08x -> %08x\n", cmu_g3d_offs[i], before[i], now);
	}
	pr_info("g3dcycle: done\n");
out:
	if (cmu)
		iounmap(cmu);
	if (pll)
		iounmap(pll);
}

static int exynos_pd_probe(struct platform_device *pdev)
{
	const struct exynos_pm_domain_config *pm_domain_cfg;
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct of_phandle_args child, parent;
	struct exynos_pm_domain *pd;
	int on, ret;

	pm_domain_cfg = of_device_get_match_data(dev);
	pd = devm_kzalloc(dev, sizeof(*pd), GFP_KERNEL);
	if (!pd)
		return -ENOMEM;

	pd->pd.name = exynos_get_domain_name(dev, np);
	if (!pd->pd.name)
		return -ENOMEM;

	pd->base = of_iomap(np, 0);
	if (!pd->base)
		return -ENODEV;

	pd->pd.power_off = exynos_pd_power_off;
	pd->pd.power_on = exynos_pd_power_on;
	pd->local_pwr_cfg = pm_domain_cfg->local_pwr_cfg;
	of_property_read_u32(np, "samsung,tzpc-base", &pd->tzpc_base);

	/*
	 * Some Samsung platforms with bootloaders turning on the splash-screen
	 * and handing it over to the kernel, requires the power-domains to be
	 * reset during boot.
	 */
	if (IS_ENABLED(CONFIG_ARM) &&
	    of_device_is_compatible(np, "samsung,exynos4210-pd"))
		exynos_pd_power_off(&pd->pd);

	on = readl_relaxed(pd->base + 0x4) & pd->local_pwr_cfg;

	/*
	 * shortcut: a domain whose power-off needs vendor APM notification
	 * (Exynos 990 G3D) is powered up once and never powered off; drop
	 * this when that notification is ported.
	 */
	pr_info("%s: initial state %s\n", pd->pd.name, on ? "on" : "off");
	if (of_property_read_bool(np, "samsung,exynos990-g3d-seq")) {
		exynos990_g3d_initial_on = on;
		if (on && of_property_read_bool(np, "samsung,exynos990-g3d-restart"))
			exynos990_g3d_restart(pd);
	}
	if (of_property_read_bool(np, "samsung,keep-on")) {
		if (!on) {
			if (of_property_read_bool(np, "samsung,exynos990-g3d-seq"))
				exynos990_g3d_pre_on(pd);
			ret = exynos_pd_power_on(&pd->pd);
			if (ret)
				return ret;
			on = 1;
		}
		pd->pd.flags |= GENPD_FLAG_ALWAYS_ON;
	}

	pm_genpd_init(&pd->pd, NULL, !on);
	ret = of_genpd_add_provider_simple(np, &pd->pd);

	if (ret == 0 && of_parse_phandle_with_args(np, "power-domains",
				      "#power-domain-cells", 0, &parent) == 0) {
		child.np = np;
		child.args_count = 0;

		if (of_genpd_add_subdomain(&parent, &child))
			pr_warn("%pOF failed to add subdomain: %pOF\n",
				parent.np, child.np);
		else
			pr_info("%pOF has as child subdomain: %pOF.\n",
				parent.np, child.np);
	}

	pm_runtime_enable(dev);
	return ret;
}

static struct platform_driver exynos_pd_driver = {
	.probe	= exynos_pd_probe,
	.driver	= {
		.name		= "exynos-pd",
		.of_match_table	= exynos_pm_domain_of_match,
		.suppress_bind_attrs = true,
	}
};

static __init int exynos4_pm_init_power_domain(void)
{
	return platform_driver_register(&exynos_pd_driver);
}
core_initcall(exynos4_pm_init_power_domain);
