#!/usr/bin/env python3
"""Carry the Samsung bootloader arguments into the Sleepyhead r8s FIT boot."""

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
anchor = '\tenv_set("board", board_info->name);\n'
text = replace_once(text, anchor, anchor + '''
	if (!strcmp(board_info->name, "r8s")) {
		const char *bootargs = exynos_prev_bl_get_bootargs();

		if (bootargs && *bootargs)
			env_set("sleepyhead_sboot_args", bootargs);
	}
''')
source.write_text(text)

text = environment.read_text()
for name, level in (("r8s_args", 5), ("r8s_args_rescue", 7)):
    text, count = re.subn(
        rf"^{name}=.*$",
        f"{name}=console=tty0 loglevel={level} panic=5 clk_ignore_unused pd_ignore_unused "
        "s3c2410_wdt.tmr_atboot=1 s3c2410_wdt.tmr_margin=60 printk.devkmsg=on ",
        text,
        flags=re.M,
    )
    if count != 1:
        raise ValueError(f"Expected one set of boot arguments for {name}")
    command = '\tsetenv bootargs "${' + name + '}";'
    text = replace_once(text, command,
        '\tif test -z "${sleepyhead_sboot_args}"; then '
        'echo Missing Samsung boot arguments; exit; fi;\n'
        '\tsetenv bootargs "${sleepyhead_sboot_args} ${' + name + '}";')

text = replace_once(text, "bootmenu_0=VibeOS=", "bootmenu_0=Sleepyhead Android=")
text = replace_once(text, "bootmenu_1=Rescue shell (USB)=", "bootmenu_1=Sleepyhead Android (verbose)=")
text = replace_once(text, "bootmenu_2=Lineage Recovery=", "bootmenu_2=Recovery=")
environment.write_text(text)
