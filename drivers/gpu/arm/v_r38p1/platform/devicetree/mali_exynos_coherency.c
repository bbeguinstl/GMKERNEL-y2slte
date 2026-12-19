// SPDX-License-Identifier: GPL-2.0
/*
 * SYSREG_G3D coherency and LLC user hints, as the stock 4.19 Exynos backend
 * (gpexbe_llc_coherency.c) programs them. Without them the GPU raises
 * SHAREABILITY_FAULTs and its MMU flush stalls into a hard lockup.
 */
#include <linux/io.h>
#include <linux/kernel.h>
#include <mali_exynos_kbase_entrypoint.h>

#define MALI_COHERENCY_ADDR	0x18420400
#define MALI_ARUSER_HINT_ADDR	0x18420420
#define MALI_AWUSER_HINT_ADDR	0x18420440
#define MALI_USER_REG4_ADDR	0x18420010

#define ACELITE			0x1
#define ACE			0x2
#define AWUSER_VALUE		0x3ffffffffULL
#define ARUSER_VALUE		0xffffffff
#define AWUSER_HINT_MASK	0x3fffff
#define LLC_USER_REG4_WRITE_MASK 0xfffc00000ULL

static void __iomem *coherency_features, *aruser_hint, *awuser_hint, *user_reg4;
static void __iomem *sysreg_dbg;

void mali_exynos_sysreg_dump(const char *why);

void mali_exynos_coherency_reg_map(void)
{
	sysreg_dbg = ioremap(0x18420000, 0x1000);
	mali_exynos_sysreg_dump("probe");
	coherency_features = ioremap(MALI_COHERENCY_ADDR, 4);
	aruser_hint = ioremap(MALI_ARUSER_HINT_ADDR, 4);
	awuser_hint = ioremap(MALI_AWUSER_HINT_ADDR, 4);
	user_reg4 = ioremap(MALI_USER_REG4_ADDR, 4);
	if (!coherency_features || !aruser_hint || !awuser_hint || !user_reg4)
		pr_err("mali: can't map the SYSREG_G3D coherency/LLC registers\n");
}

void mali_exynos_coherency_reg_unmap(void)
{
	if (coherency_features)
		iounmap(coherency_features);
	if (aruser_hint)
		iounmap(aruser_hint);
	if (awuser_hint)
		iounmap(awuser_hint);
	if (user_reg4)
		iounmap(user_reg4);
	coherency_features = aruser_hint = awuser_hint = user_reg4 = NULL;
}

void mali_exynos_coherency_set_coherency_feature(void)
{
	if (coherency_features)
		__raw_writel(ACELITE | ACE, coherency_features);
}

void mali_exynos_llc_set_aruser(void)
{
	if (aruser_hint)
		__raw_writel(ARUSER_VALUE, aruser_hint);
}

void mali_exynos_llc_set_awuser(void)
{
	if (awuser_hint && user_reg4) {
		__raw_writel(AWUSER_VALUE & AWUSER_HINT_MASK, awuser_hint);
		__raw_writel((AWUSER_VALUE & LLC_USER_REG4_WRITE_MASK) >> 22, user_reg4);
	}
}

void mali_exynos_sysreg_dump(const char *why);

/* debug (x1slte): dump SYSREG_G3D to compare a boot after TWRP with a normal one.
 * Only offsets the stock driver touches: others abort the bus. IRQ-safe. */
void mali_exynos_sysreg_dump(const char *why)
{
	static const u32 offs[] = { 0x000, 0x004, 0x010, 0x400, 0x420, 0x440 };
	int i;

	if (!sysreg_dbg)
		return;
	for (i = 0; i < ARRAY_SIZE(offs); i++)
		pr_info("g3dsysreg %s %03x=%08x\n", why, offs[i], readl(sysreg_dbg + offs[i]));
}
