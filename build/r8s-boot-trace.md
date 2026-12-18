# r8s Android init diagnostic build

Start from exynos9830_defconfig, merge r8s.config and r8s_boot_diag.config,
keep INITRAMFS_SOURCE empty, and package only the SM-G780F. The external
Android ramdisk and the Samsung outer DTBO use the normal r8s boot path.

The r8s Sleepyhead Recovery's 4.19 kernel maps log_pstore at
0xeb308000 (32 KiB). Its second 16 KiB is the pmsg slot at 0xeb30c000,
already reserved by the Linux 7 r8s device tree. The diagnostic options
copy PID 1 messages and kernel warnings after SYSTEM_RUNNING for the
first two minutes. PID 1 exec events name the binary and return code.
The existing early markers and fatal exception record are also retained.
The regular r8s profile leaves these diagnostic options disabled.

The diagnostic framebuffer console defaults to the 16x32 Terminus
font when no font is requested by the boot arguments. Record the
screen from startup to reset to retain visible messages even if the
bootloader clears both RAM logs.

After a reset, enter recovery on the first available boot and collect
both files before booting Android again:

    adb exec-out cat /sys/fs/pstore/pmsg-ramoops-0 > r8s-init-pmsg.bin
    adb exec-out cat /proc/last_kmsg > r8s-last-kmsg.bin

The pmsg file holds a rolling 16 KiB trace. A force restart or memory
reset can still erase it. If the file is absent, save the recovery
dmesg too, including its persistent_ram and ramoops messages.
