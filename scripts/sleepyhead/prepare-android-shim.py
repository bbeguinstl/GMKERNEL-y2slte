#!/usr/bin/env python3
"""Prepare the pinned r8s U-Boot build for the Sleepyhead Android FIT."""

import re
import sys
from pathlib import Path


def replace_once(source, before, after):
    if source.count(before) != 1:
        raise ValueError(f"Unexpected pinned U-Boot source: {before}")
    return source.replace(before, after)


root = Path(sys.argv[1])
board = root / "board/samsung/exynos-mobile"
source = board / "exynos-mobile.c"
environment = board / "exynos990-r8s.env"

text = source.read_text()
anchor = "int misc_init_r(void)\n"
project_arguments = r'''/*
 * The Samsung command line contains legacy 4.19 debug options. Preserve
 * every androidboot property verbatim but keep the command line below
 * Linux arm64 COMMAND_LINE_SIZE. Set it directly instead of expanding the
 * previous bootloader string through the U-Boot shell.
 */
static int sleepyhead_r8s_bootargs(void)
{
	char arguments[2048] = "console=tty0 loglevel=7 ignore_loglevel "
		"fbcon=font:TER16x32 clk_ignore_unused pd_ignore_unused panic=5 "
		"printk.devkmsg=on loop.max_part=7 "
		"firmware_class.path=/vendor/firmware "
		"pstore.kmsg_bytes=16384 log_buf_len=2M "
		"s3c2410_wdt.tmr_atboot=1 s3c2410_wdt.tmr_margin=60 "
		"sysctl.kernel.panic_on_rcu_stall=1";
	const char *next = exynos_prev_bl_get_bootargs();
	static const char stock_ufs[] = "androidboot.boot_devices=13100000.ufs";
	static const char mainline_ufs[] =
		"androidboot.boot_devices=13100000.ufs,soc@0/13100000.ufs";
	size_t used = strlen(arguments);
	unsigned int android_properties = 0;
	bool found_ufs = false;

	if (!next)
		return -ENOENT;

	while (*next) {
		const char *start = next;
		size_t length;

		while (*next && *next != ' ' && *next != '\t')
			next++;
		length = next - start;
		while (*next == ' ' || *next == '\t')
			next++;

		if (length <= 12 || strncmp(start, "androidboot.", 12))
			continue;

		/*
		 * Android derives the device path from the platform ancestor
		 * of each GPT partition. The 7.x SoC bus is a platform parent
		 * of UFS, unlike the older Samsung device tree.
		 */
		if (length == sizeof(stock_ufs) - 1 &&
		    !strncmp(start, stock_ufs, length)) {
			if (found_ufs)
				continue;
			start = mainline_ufs;
			length = sizeof(mainline_ufs) - 1;
			found_ufs = true;
		}
		if (length + 1 >= sizeof(arguments) - used)
			return -E2BIG;

		arguments[used++] = ' ';
		memcpy(arguments + used, start, length);
		used += length;
		android_properties++;
	}

	if (!android_properties)
		return -EINVAL;

	arguments[used] = '\0';
	return env_set("bootargs", arguments);
}

'''
text = replace_once(text, anchor, project_arguments + anchor)
anchor = '\tenv_set("board", board_info->name);\n'
text = replace_once(text, anchor, anchor + '''
	if (!strcmp(board_info->name, "r8s") && !sleepyhead_r8s_bootargs())
		env_set("sleepyhead_android_ready", "yes");
''')
source.write_text(text)

text = environment.read_text()
for name in ("r8s_args", "r8s_args_rescue"):
    text, count = re.subn(rf"^{name}=.*\n", "", text, flags=re.M)
    if count != 1:
        raise ValueError(f"Expected one set of boot arguments for {name}")
    command = '\tsetenv bootargs "${' + name + '}";'
    text = replace_once(text, command,
        '\tsetenv stdout serial,vidconsole; setenv stderr serial,vidconsole;\n'
        '\tif test "${sleepyhead_android_ready}" != yes; then '
        'echo Sleepyhead: invalid Samsung boot arguments; exit; fi;\n'
        '\techo Sleepyhead: launching Linux 7 from the boot FIT; sleep 2;')

text = replace_once(text, "bootmenu_0=VibeOS=", "bootmenu_0=Sleepyhead Android=")
text = replace_once(text, "bootmenu_1=Rescue shell (USB)=", "bootmenu_1=Sleepyhead Android (diagnostics)=")
text = replace_once(text, "bootmenu_2=Lineage Recovery=", "bootmenu_2=Recovery=")
environment.write_text(text)
