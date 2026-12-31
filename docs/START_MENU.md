# Start menu

The Start menu discovers registrations in `/apps`, then unregistered `.wiz`
and `.elf` executables in `/bin` and `/home/Applications`. Registrations and
package IDs retain their existing precedence and duplicate suppression.

The catalog grows as apps are discovered; there is no 16-app catalog cap.
The existing scan budget remains 4096 directory entries per discovery root.
If metadata allocation fails, the worker keeps the previous complete snapshot.

The panel fits the display. Its footer has Settings on the left and Power on
the right. Settings opens the desktop preferences or brings its window forward.
Open Power for a vertical list of Sleep, Shut down and Restart. From search,
press Tab to move through Settings and Power, Enter to open the focused control,
and the arrow keys in the Power flyout to choose an
action. Escape closes the flyout before dismissing the Start menu.
When the list is longer than the viewport, the header shows the visible range
and previous/next page buttons. Scroll the mouse wheel to move by rows, or use
Page Up, Page Down, Home and End. Opening Start resets the view to the first
page. Clicking a visible row launches that row's original catalog entry.

Open Start and type to filter by app name or ID, ignoring letter case.
Backspace edits the query. Click a match or press Enter to launch the first
visible result. Escape clears the search, and Escape on an empty query closes
Start. The Power button stays visible while searching.

**Settings → Start** offers Blue + START (the default), Muted + START, and
Icon only. All three use Explorer's `.wiz` icon. A selection takes effect
immediately and is saved in `/etc/start.cfg` on a persistent system disk.
Recovery sessions use a RAM filesystem, so their choices last until reboot.

The resource worker loads icons for the visible rows and one page ahead.
Scrolling lets pending icon loads finish. Rendering and scrolling do not
read the filesystem. Already loaded menu icons are shared between
snapshots. A catalog refresh or resolution change clamps the viewport to the
current row count. Painting, hit testing and retained menu caches use the same
viewport offset.

## Verification

`python3 tests/run_image_tests.py` runs sanitizer coverage for growing catalogs,
visible-page icon demand, snapshot sharing, allocation failures and viewport
boundaries. After `make wyzar settings.elf`, `python3 tests/qemu_start_menu_test.py` creates
an isolated test ISO using the existing `initrd.tar`, injects 40 apps, and checks
mouse paging, wheel input, keyboard navigation, reopen behavior and launching
beyond index 16 at 1024x768 and 800x600. It leaves the persistent USB image alone.

## Sleep behavior

The OS currently implements task sleep and CPU idle halt. `task_sleep_ms(ms)`
marks the calling task blocked until a timer deadline, then yields the CPU so
other ready tasks can run. After the deadline, the scheduler makes it runnable;
execution resumes when it is scheduled. If there is no runnable work, the CPU
enables interrupts and uses `hlt`, waking on an interrupt. Event-driven workers
can also block until a producer publishes work and wakes them.

The Sleep action supports legacy ACPI S1 on firmware with a usable `_S1`
state, a fixed power button and a single legacy PM1 register block. It is
limited to single CPU operation and the software compositor. It syncs mounted
storage without unmounting it, enters S1 and uses the power button as the fixed
wake source. S1 retains the running system context, so the same desktop can
resume. A firmware timeout disables Sleep for the rest of the session.

Sleep appears unavailable outside that configuration. The S1 register
sequence has host coverage. Physical sleep and wake still need verification.

The captured ThinkPad E470 firmware advertises S0, S3, S4 and S5, with no S1.
On this firmware the menu shows **Needs S3 support**. S3 keeps RAM powered
while the CPU and devices power down. Firmware starts the CPU at an address
provided by the kernel, and the kernel restores the running session.

The experimental S3 probe suspends during boot in QEMU TCG with one CPU and
no system disk attached. On wake it restores CPU state, timer interrupts,
and the PS/2 keyboard, then continues to the recovery desktop. Run it in WSL with
`make .storage-test/wyzar-s3-probe initrd.tar init.elf` followed by
`python3 tests/qemu_acpi_s3_probe_test.py`.

The test script accepts `--runtime` to select Sleep from the running desktop.
Use `--usb` to exercise the emulated VGA and xHCI controller with USB input
and a disposable copy of `wyzar-usb.img` mounted as the system disk. The
test writes before and after wake, shuts down, and checks the ext4 volume
and file contents. The live-desktop probe runs only under QEMU TCG.

For a first wake test on the E470, build `wyzar`, `.storage-test/wyzar-s3-probe`,
`init.elf`, and `initrd.tar`, then run `python3 tools/make_e470_sleep_test.py`.
Write `wyzar-e470-sleep-test.img` to a spare USB stick. The default boot option
starts recovery. Select **E470 S3 wake test - press power to wake** to enter S3
before PCI device discovery with one active CPU. Press the power button once
after the laptop enters sleep. A successful run reaches the recovery desktop
and records `s3: desktop presented after wake` in `/bootlog.txt`. If the
firmware or timer check skips the test, the boot log records that outcome.

If the light returns to full brightness with a dark screen, use **E470 wake
handoff - reboot on wake**. This entry asks the chipset to reboot as soon as
firmware enters the kernel wake code. Watch for the Lenovo logo or boot menu.
Record whether it appears spontaneously or after a brief power-button press.
The E470 test temporarily masks the captured firmware's GPE enables and arms
the fixed power button. The desktop-resume entry restores the prior enables.

If the screen stays dark for both entries, select **E470 wake handoff - power
off on wake**. This pre-mount test reads back the installed firmware wake
vector before sleeping. Its real-mode wake entry uses the firmware's S5
sleep type to request power-off. Wait through a few pulses. If the power
light is still pulsing, briefly tap the power button once. Record whether
the light stays off, keeps pulsing, or stays solid.

If the power-off entry appears to restart the machine, select **E470 kernel
wake - restart after 15 seconds**. Once the kernel has recovered its stack,
keyboard and timer and finished ACPI wake processing, it waits 15 seconds
and requests a restart. Time from the light turning solid to the reboot.
Firmware startup can add time before the Lenovo logo appears.

For a solid light and black screen on the timed restart, try **E470 wake
complete - power off**. It issues the same S5 request as the handoff test
after returning to the 64-bit kernel, restoring the timer, and completing
ACPI wake processing. If the light stays solid, try **E470 kernel return -
power off**, which sends S5 immediately after verifying the original stack
return and page table, before keyboard or timer setup. Record power-off,
visible reboot, and sustained solid light as distinct outcomes.

If kernel return causes a restart but wake complete stays dark, select
**E470 keyboard and timer - timed power off**. Time from the light turning
solid to the first power change. The kernel polls the ACPI power-management timer
to issue the same power-off request at roughly 3 seconds for a keyboard
configuration failure, 12 seconds for a timer interrupt timeout, or 24 seconds
when both checks pass. It issues all three signals before ACPI wake completion.
Time spent in firmware or visibly restarting the laptop can shift the observation.

Enabling Sleep on the E470 still requires suspending and restoring its active
Intel display, USB controller and mounted storage, input, audio, and secondary
CPUs, followed by a suspend and resume test on the laptop.
