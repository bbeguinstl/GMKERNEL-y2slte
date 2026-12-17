# SPDX-License-Identifier: GPL-2.0

# Samsung Exynos 990 Android DTBO sources. The build script selects the
# model-specific entries from build/dtconfigs.
dtb-y += $(patsubst $(src)/%.dtso,%.dtbo,$(wildcard $(src)/exynos990-*_eur_open_*.dtso))
