# Start menu

The Start menu discovers registrations in `/apps`, then unregistered `.wiz`
and `.elf` executables in `/bin` and `/home/Applications`. Registrations and
package IDs retain their existing precedence and duplicate suppression.

The catalog grows as apps are discovered; there is no 16-app catalog cap.
The existing scan budget remains 4096 directory entries per discovery root.
If metadata allocation fails, the worker keeps the previous complete snapshot.

The panel fits the display and reserves its footer for Restart and Shut down.
When the list is longer than the viewport, the header shows the visible range
and previous/next page buttons. Scroll the mouse wheel to move by rows, or use
Page Up, Page Down, Home and End. Opening Start resets the view to the first
page. Clicking a visible row launches that row's original catalog entry.

Open Start and type to filter by app name or ID, ignoring letter case.
Backspace edits the query. Click a match or press Enter to launch the first
visible result. Escape clears the search, and Escape on an empty query closes
Start. The Restart and Shut down controls stay visible while searching.

**Settings → Start** offers Blue + START (the default), Muted + START, and
Icon only. All three use Explorer's `.wiz` icon. A selection takes effect
immediately and is saved in `/etc/start.cfg` on a persistent system disk.
Recovery sessions use a RAM filesystem, so their choices last until reboot.

Icons for visible rows load in the resource worker; rendering and scrolling
do not read the filesystem. Already loaded menu icons are shared between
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

Whole-machine suspend/resume is not implemented. The Start menu currently
offers Restart and Shut down, with no Sleep action. Task sleep does not suspend
devices, turn off the display, or save a session to disk. ACPI sleep support in
the bundled library alone does not provide OS suspend: device quiescing,
platform sleep entry, wake handling and device restoration still need integration.
