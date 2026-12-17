# x1slte boot trace

The x1slte configuration enables CONFIG_EXYNOS990_BOOT_TRACE. The kernel
writes early markers and printk messages to the recovery's 16 KiB pmsg slot.
The build adds initcall_debug and log_buf_len=2M to the x1slte command line.

After a failed boot, enter recovery and collect the files before rebooting.

    adb exec-out cat /sys/fs/pstore/pmsg-ramoops-0 > x1slte-boot-trace.txt
    adb shell ls -l /sys/fs/pstore

M291 means the kernel entered with the MMU off. M292 means CPU setup
completed before the MMU switch. M293 means setup_arch reached the
trace mapping. The first two markers are skipped if the MMU was already on.
The ring may overwrite older markers as it fills.

XFDT records the FDT physical address, size and whether a mapping existed.
XFLT records the exception syndrome, fault address and PC. The fields are
hexadecimal. A fatal exception freezes the trace. A panic may also leave
dmesg-ramoops-0 in pstore.

The trace stops copying printk messages once the system is running.
Recovery may expose older data if the bootloader cleared the slot or the
kernel never reached a marker. Check for the markers and boot messages.
