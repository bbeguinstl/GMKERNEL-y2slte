/* SPDX-License-Identifier: GPL-2.0 */
/*
 * ASoC helpers the 4.19 vendor audio drivers use and mainline dropped, with
 * their old behaviour: pin names get the component's name prefix.
 */
#ifndef __SOUND_SAMSUNG_SOC_COMPAT_H
#define __SOUND_SAMSUNG_SOC_COMPAT_H
#include <linux/slab.h>
#include <sound/soc.h>

static inline int __samsung_component_pin(struct snd_soc_component *component,
		const char *pin, int (*fn)(struct snd_soc_dapm_context *, const char *))
{
	struct snd_soc_dapm_context *dapm = snd_soc_component_to_dapm(component);
	char *full;
	int ret;

	if (!component->name_prefix)
		return fn(dapm, pin);
	full = kasprintf(GFP_KERNEL, "%s %s", component->name_prefix, pin);
	if (!full)
		return -ENOMEM;
	ret = fn(dapm, full);
	kfree(full);
	return ret;
}

static inline int snd_soc_component_force_enable_pin(
		struct snd_soc_component *component, const char *pin)
{
	return __samsung_component_pin(component, pin, snd_soc_dapm_force_enable_pin);
}

static inline int snd_soc_component_enable_pin(
		struct snd_soc_component *component, const char *pin)
{
	return __samsung_component_pin(component, pin, snd_soc_dapm_enable_pin);
}

static inline int snd_soc_component_disable_pin(
		struct snd_soc_component *component, const char *pin)
{
	return __samsung_component_pin(component, pin, snd_soc_dapm_disable_pin);
}
#endif
