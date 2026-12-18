/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __ASM_EXYNOS990_BOOT_TRACE_H
#define __ASM_EXYNOS990_BOOT_TRACE_H

/* The second 16 KiB of log_pstore is the recovery's pmsg slot. */
#define EXYNOS990_TRACE_ADDR 0xeb30c000
#define EXYNOS990_TRACE_SIZE 0x4000
#define EXYNOS990_TRACE_MAGIC 0x43474244
#define EXYNOS990_TRACE_ENTRY 0x3139324d /* M291 */
#define EXYNOS990_TRACE_PRE_MMU 0x3239324d /* M292 */
#define EXYNOS990_TRACE_SETUP 0x3339324d /* M293 */
#define EXYNOS990_TRACE_FAULT 0x544c4658 /* XFLT */
#define EXYNOS990_TRACE_FDT 0x54444658 /* XFDT */

#ifndef __ASSEMBLY__
#include <linux/init.h>
#include <linux/types.h>

#ifdef CONFIG_EXYNOS990_BOOT_TRACE
void __init exynos990_boot_trace_init(void);
void exynos990_boot_trace_log(const char *text, size_t len, bool newline, int level);
void exynos990_boot_trace_error(u32 tag, u64 a, u64 b, u64 c, u64 d);
#else
static inline void exynos990_boot_trace_init(void) {}
static inline void exynos990_boot_trace_error(u32 tag, u64 a, u64 b, u64 c, u64 d) {}
#endif
#endif
#endif
