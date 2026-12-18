# r8s TEEgris v4 bring-up

This profile uses the Samsung driver and userspace ABI from the project's
4.19 reference (a9dc6ff0cf9b0f852ccd420ff5319737d4e0d8ab). The r8s DTB carries
the event and panic SPIs from that source, 222 and 223. The secure firmware
still verifies and runs the existing trusted applications. Keep the stock
device permissions and enforcing SELinux policy.

This port enables the transport, socket and shared-memory devices, IRS
and TEEgris logging. Frequency boosting and the legacy normal-world file
system extension are outside this boot profile.

The companion ColorOS vendor change f58873f412cb7e5e8354ea12f320bab4787a78db
declares the existing watchdogd service user explicitly. A boot-only ZIP
cannot update vendor. The r8s diagnostic kernel allows a 300-second
handoff while retaining the hardware watchdog so the old vendor can be
used for a bounded boot diagnostic. The regular profile keeps the existing
handoff timeout.

Before the next physical test, verify that the ROM contains the watchdogd
declaration. Confirm that watchdogd opens the hardware watchdog and that
the Samsung service reaches vendor.tzdaemon=Ready. Those are runtime
checks that a successful kernel build cannot establish.
