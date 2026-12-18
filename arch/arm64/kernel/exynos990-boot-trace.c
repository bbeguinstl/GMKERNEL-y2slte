// SPDX-License-Identifier: GPL-2.0-only
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/printk.h>
#include <linux/sched.h>
#include <asm/barrier.h>
#include <asm/exynos990-boot-trace.h>
#include <asm/fixmap.h>

/* Match the persistent RAM header used by the 4.19 recovery. */
#define TRACE_CAPACITY (EXYNOS990_TRACE_SIZE - 3 * sizeof(u32))

static_assert((EXYNOS990_TRACE_ADDR & (SZ_16K - 1)) == 0);
static_assert(TRACE_CAPACITY >= 4 + 4 * 17 + 1);

static u32 __iomem *trace_map;
static u32 trace_busy, trace_pos, trace_used;
static bool trace_frozen;

static __always_inline void trace_word(u32 __iomem *p, u32 value)
{
	WRITE_ONCE(*(u32 __force *)p, value);
}

static __always_inline bool trace_trylock(void)
{
	unsigned int busy;

	/* An exception can interrupt a writer, so never wait or retry. */
	asm volatile("ldaxr %w0, %1\n"
		     "cbnz %w0, 1f\n"
		     "stxr %w0, %w2, %1\n"
		     "b 2f\n"
		     "1: clrex\n"
		     "2:"
		     : "=&r" (busy), "+Q" (trace_busy)
		     : "r" (1) : "memory");
	return !busy;
}

static __always_inline void trace_append(const char *text, size_t len,
					 bool newline, bool freeze)
{
	u32 __iomem *mark = READ_ONCE(trace_map);
	char __force *ring;
	u32 pos;
	size_t i;

	if (!mark || !trace_trylock())
		return;
	if (trace_frozen)
		goto unlock;
	ring = (char __force *)(mark + 3);
	pos = trace_pos;
	for (i = 0; i < len + newline; i++) {
		WRITE_ONCE(ring[pos], i < len ? text[i] : '\n');
		if (++pos == TRACE_CAPACITY)
			pos = 0;
	}
	trace_pos = pos;
	trace_used = min_t(size_t, trace_used + len + newline, TRACE_CAPACITY);
	dsb(sy);
	trace_word(mark + 1, pos);
	trace_word(mark + 2, trace_used);
	dsb(sy);
	trace_frozen = freeze;
unlock:
	asm volatile("stlr wzr, %0" : "=Q" (trace_busy) : : "memory");
}

void noinstr __noscs exynos990_boot_trace_log(const char *text, size_t len,
					      bool newline, int level)
{
	/*
	 * SYSTEM_RUNNING is set before the first exec of Android init.
	 * Preserve the important messages from that stage in diagnostic builds.
	 */
	if (system_state >= SYSTEM_RUNNING) {
		if (!IS_ENABLED(CONFIG_EXYNOS990_BOOT_TRACE_INIT))
			return;
		if (time_after_eq(jiffies, INITIAL_JIFFIES + 120 * HZ))
			return;
		if (current->pid != 1 && level > LOGLEVEL_WARNING)
			return;
	}
	trace_append(text, len, newline, false);
}

void noinstr __noscs __attribute__((no_stack_protector))
exynos990_boot_trace_error(u32 tag, u64 a, u64 b, u64 c, u64 d)
{
	static const char hex[] = "0123456789abcdef";
	u64 values[] = { a, b, c, d };
	char record[4 + 4 * 17] __uninitialized;
	unsigned int i, j, n = 0;

	for (i = 0; i < 4; i++)
		WRITE_ONCE(record[n++], tag >> (8 * i));
	for (i = 0; i < 4; i++) {
		WRITE_ONCE(record[n++], ' ');
		for (j = 0; j < 16; j++)
			WRITE_ONCE(record[n++], hex[(values[i] >> (60 - 4 * j)) & 0xf]);
	}
	trace_append(record, n, true, true);
}

void __init exynos990_boot_trace_init(void)
{
	u32 __iomem *mark;
	unsigned int offset;

	for (offset = 0; offset < EXYNOS990_TRACE_SIZE; offset += PAGE_SIZE)
		__set_fixmap(FIX_X1SLTE_BOOT_LOG - offset / PAGE_SIZE,
			     (EXYNOS990_TRACE_ADDR & PAGE_MASK) + offset,
			     FIXMAP_PAGE_IO);
	dsb(ishst);
	isb();
	mark = (u32 __iomem *)(__fix_to_virt(FIX_X1SLTE_BOOT_LOG) +
			       (EXYNOS990_TRACE_ADDR & ~PAGE_MASK));
	trace_word(mark, 0);
	trace_word(mark + 1, 4);
	trace_word(mark + 2, 4);
	trace_word(mark + 3, EXYNOS990_TRACE_SETUP);
	dsb(sy);
	trace_word(mark, EXYNOS990_TRACE_MAGIC);
	dsb(sy);
	trace_pos = 4;
	trace_used = 4;
	WRITE_ONCE(trace_map, mark);
}
