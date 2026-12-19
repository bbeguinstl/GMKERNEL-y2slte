# shortcut: the BSP code keys on CONFIG_SOC_EXYNOS9830, defined here only so the
# kbase Kconfig defaults stay untouched; make it a real symbol if more drivers need it.
subdir-ccflags-y += -DCONFIG_SOC_EXYNOS9830=1 \
	-I$(srctree)/drivers/video/fbdev/exynos/compat \
	-include $(srctree)/drivers/video/fbdev/exynos/compat/dpu_compat.h
obj-$(CONFIG_EXYNOS_DPU30)	+= panel/ dpu30/
