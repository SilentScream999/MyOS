# Laptop battery status

The taskbar shows a battery icon when ACPI exposes a system-battery slot.
Click it for charge percentage, charging/discharging/idle status and AC adapter
connection. Desktops with no system battery have no battery icon. An empty
removable slot or failed reading displays unavailable status rather than a
made-up percentage. Escape or clicking outside dismisses the popup.

The horizontal icon preserves its proportions at every taskbar size. Its left
wall continues into a low upright plug head inset into the top-left corner when AC is connected. A green bolt
crossing the top centre additionally marks charging. Charge fills the full
interior height from left to right; a thin contrast edge keeps the bolt visible
without cutting a rectangular gap in the level. Low charge uses an amber fill.
The compact artwork is 40 by 27 pixels at a 60-pixel taskbar, with a shallower
battery body; it scales uniformly with the bar.
The visible battery body is vertically centred in the tray, with the plug and
bolt protruding above it; their extra canvas space does not push the body down.
The artwork sits slightly toward the speaker within its existing click target
(four pixels at a 60-pixel taskbar).

The popup is CPU rasterized into the shared shell popup cache and repainted
when its content changes. Cached pixels are copied for subsequent repairs;
the popup is compatible with retained GPU desktop composition/presentation,
but its text and background are not drawn by GPU primitives.

AC connection and battery activity are independent. A positive discharge rate
can coexist with connected AC and remains visible as discharging. Some firmware
leaves the discharge flag set while the rate is zero above its recharge threshold;
confirmed AC plus zero rate is displayed as **Not charging**. Raw `_BST` bits
and rate remain unchanged in `/run/battery.txt`. This distinction is also used
by the [Linux ACPI battery driver](https://github.com/torvalds/linux/blob/master/drivers/acpi/battery.c).
Unknown rate is not treated as zero. A full battery reporting charge with zero
rate is likewise shown as not charging.

For the E470 specifically, Lenovo documents that charging does not restart
above 95% ([E470 User Guide, printed page 22](https://download.lenovo.com/pccbbs/mobiles_pdf/e470_e470c_ug_en.pdf)).
Holding at 98% after reconnecting can therefore be expected. The owner's Windows
comparison also reports plugged in, not charging. This does not establish the
cause of every charging problem or prove what Wyzar's raw rate was. Recheck
actual charging after normal use takes the level below the restart threshold.
Wyzar implements information/status queries, not charge-limit, inhibit-charge
or forced-discharge controls. On the captured E470 firmware, `_BIF`/`_BST` write
the EC battery-data bank selector as part of obtaining those readings.

The BSP battery task polls every five seconds, outside rendering. It reads
`PNP0C0A` devices using `_STA`, `_BIX` with `_BIF` fallback, and `_BST`, and
`ACPI0003` adapters using `_PSR`. Up to eight packs are combined by capacity,
converting charge units to energy using design voltage. Unknown units,
capacity or presence prevent an aggregate percentage. Time remaining requires
three consistent discharging estimates; unknown rates and mixed charge/discharge
activity suppress it. Estimates are approximate and depend on current workload.

Static battery information (`_BIX`/`_BIF`, including identification strings) is
cached for five minutes, refreshed on removal/reinsertion or AC transitions, and retried after
30 seconds if unavailable. Live status still updates five seconds after the
previous poll finishes. EC handshakes spin for at most 50 microseconds before
sleeping; the 20 ms handshake timeout remains bounded. The clock uses the
boot-calibrated TSC frequency, avoiding repeated CPUID queries in wait loops.
Idle SCI scans run every 250 ms, and status-only changes damage the tray and
open battery popup rather than repainting the entire desktop.
The E470 additionally checks the cheap EC status port every 20 ms. Native SCI
interrupts request immediate dispatch, and a consumed EC query immediately
drains the HKEY queue. Empty HKEY AML is otherwise evaluated only every
500 ms; it previously ran every 20 ms along with full SCI scans. This reduces
idle firmware work without slowing the EC status check. Host regression tests
cover idle scan counts, immediate interrupts/queries and delayed-worker catchup.
Actual CPU improvement requires a native measurement rather than an emulator
timing claim. `/run/battery.txt` includes cumulative `worker_cpu_us_total`,
`worker_loops_total`, `hkey_polls_total` and `sci_dispatches_total` alongside
the existing battery-sample counters; these include the worker's event work,
which Task Manager accounts to the same battery task.

Task Manager refreshes process CPU usage about once a second. Five-second
battery samples and occasional firmware events can produce a brief peak in
one refresh even when the intervening idle readings are low. For example,
17 ms of scheduled CPU work in a one-second window is 1.7% of one logical
processor. This explains a possible peak, rather than identifying a specific
event from the percentage alone. Compare `sample_cpu_us` and changes in
`worker_cpu_us_total` over a known interval if investigating sustained load.

Verbose power logs are off by default. Build with `POWER_DIAGNOSTICS=1` to
restore EC/HKEY register dumps, audio-control messages, Fn wake snapshots and
the timed post-wake EC monitor. Disabled diagnostic blocks perform no extra
EC reads or observational AML evaluations. Errors, timeouts, missing-drive
warnings and basic sleep/resume messages remain enabled. `/run/battery.txt`
and its CPU counters remain available in normal builds. This flag does not
change the 20/250/500 ms event-service timings or five-second battery sampling.

The E470 idle reports captured on December 13 measured 117,788 microseconds
of worker CPU over 25,149 milliseconds (0.468% of one logical CPU). Last-sample
CPU times were 10,529 and 10,319 microseconds; polling counts matched the
configured rates, with no EC failures or executed heavy EC events.

The idle-IRQ candidate avoids repeating PIC masking, ELCR programming and
`irq_register(9,...)` every 20 ms when SCI is already armed. It checks the real
PIC mask once; pending interrupts, suspend, failed ECs and externally masked
IRQs retain the full masking/rearm path. This reduces an idle finish call from
eight port accesses to one, without changing the battery or hotkey intervals.
The report adds `ec_irq_rearms_total` and `ec_irq_idle_skips_total` so hardware
captures can confirm how often each path runs.

Three subsequent E470 reports measured 0.302% and 0.350% over consecutive
45-second intervals, or 0.326% across 90.724 seconds (about 30% below the
earlier 0.468% observation). Of 4,487 worker iterations, 4,451 skipped idle IRQ
reprogramming and 36 rearmed delivery. No EC failures/heavy firmware events
were recorded. The second interval crossed the normal five-minute metadata
refresh. These are separate native observation windows, not a controlled
benchmark. The owner confirmed volume keys and power-button sleep/wake remain
functional, and reported that the remaining greater-than-1% peak repeats every
five seconds, matching the battery-sampling interval.

The sample report now separates scheduled CPU time into
`sample_ac_before_cpu_us`, `sample_presence_cpu_us`,
`sample_information_cpu_us`, `sample_status_cpu_us` and
`sample_ac_after_cpu_us`. These measure the existing AC, `_STA`, `_BIX`/`_BIF`
and `_BST` evaluations; no new firmware calls or log messages are added.
Information time is zero when cached metadata remains valid. The values are
per sample, summed across packs/adapters, and exclude time spent sleeping.
They identify which firmware evaluations merit optimization before changing
EC wait/handshake behavior. They do not by themselves measure busy-wait time
separately from other CPU work inside an evaluation.

Whole-worker profiling additionally publishes `last_update_*` and
`peak_update_*` CPU timings, with separate `tick_ms` fields. Each completed
update includes event processing, battery reads/EC ownership, report formatting,
RAM-file publication, warning/UI work and the final IRQ/power-button work.
`other_cpu_us` accounts for the remaining loop overhead; the components sum
to the total. Sleep/wait time spent off CPU is excluded. The report necessarily
describes the previous completed update, because the cost of publishing the
current report is not known until after it is written. The peak record covers
sampled updates since boot and can therefore describe initial metadata work;
use its timestamp when interpreting it. Maximum loop and event CPU counters
also cover iterations that did not sample the battery. Formatting time includes
the diagnostic fields themselves. No additional firmware calls or verbose logs
are introduced, and polling intervals remain unchanged.

The next optimization uses an 80 KiB bounded cache for small runtime AML
allocations (64--1024-byte slots). Namespace initialization, larger objects
and cache exhaustion retain the ordinary heap; frees identify cached slots
and reject invalid/double frees. This avoids repeated first-fit heap scans
for short-lived interpreter objects without caching or skipping battery data.
`aml_runtime_alloc_hits_total` and `aml_runtime_alloc_fallbacks_total` show
whether the runtime benefits. The allocator metadata is serialized on the BSP,
where this backend executes all AML. Native CPU savings are not yet established.

The battery report is now a mounted, read-only file backed by a fixed 8 KiB
snapshot. Each publication copies the completed text and updates its size and
revision under its own short snapshot lock. It neither allocates/frees a RAMFS data
buffer nor reads the RTC for file timestamps, and it does not issue a separate
truncate. Reads/stat/directory sizes remain live, including after shorter
reports. `report_publish_failures_total` detects rejected oversized snapshots.
The previous early publication stall was not isolated to allocation, locking,
copying or RTC work; this change excludes allocation and RTC work from the
new path, while the existing publication CPU timing still measures lock/copy
cost. No EC command, hotkey setup, wait policy or polling interval is changed.

The first snapshot version still acquired the global filesystem mutex. The
populated native report showed ordinary publication at 3 microseconds but an
early 1.33-second publication peak remained. That mutex is also held across USB
enumeration and other storage work. Publication/read/stat now use a separate
CPU-owned IRQ-safe snapshot lock, so they no longer wait on disk activity.
Only bounded kernel-memory copies occur under that lock. Reads copy through
an at-most-8-KiB stack snapshot and release the lock before touching the caller's
destination, allowing user-memory faults outside the critical section. The
global filesystem mutex is forbidden in the snapshot's host regression, which
also checks concurrent writers/readers for mixed snapshots. Native confirmation
that the early publication peak is gone was supplied in the next report:
the largest update used 12.062 ms CPU, compared with 1.334 seconds in the
previous run. Both the latest update and the peak update recorded 3 microseconds
in publication. The latest complete update used 3.310 ms, with zero EC or
publication failures. This establishes success for that run rather than an
average-CPU benchmark across identical workloads.

AC is read before and after the battery queries. If it changes during a sample,
the UI waits for the next coherent status instead of displaying a mixed reading.

Discharging at 15% opens a low-battery popup; 5% or firmware's critical bit
escalates it. Warnings are latched until AC returns, the pack is removed or
charge reaches 20%, so a dismissed warning does not reopen every poll. There
is no automatic shutdown or charging-limit control.

## Hardware tests

First target: ThinkPad E470. Follow with Acer Nitro 5 AN517-54 and the owner's
Dell laptop (record the exact model). None is marked verified yet.

1. Boot with AC connected. Check percentage against firmware/another OS,
   allow five seconds for an update and open the tray popup.
2. Disconnect AC. Check discharging and AC disconnected; reconnect and check
   AC connected and charging or idle. Repeat while the popup is open.
3. Boot on battery and check the same readings. Retest E470 volume/Fn hotkeys
   while polling runs; both paths share EC ownership and the firmware Global Lock.
4. If the machine supports removing a battery, verify absent/unavailable status
   and reinsertion. Avoid drawing conclusions about a second pack from one-pack
   testing. Check a desktop has no battery icon.
5. Save `cp /run/battery.txt /home/battery-e470-ac.txt` and corresponding
   battery-only/reconnected reports. Also save `/run/boot.log` if discovery fails.
   `/run/battery.txt` is refreshed in RAM; copying to `/home` saves it to storage.
   Raw `4294967295` means ACPI's unknown value. Record laptop model and BIOS version.
   `sample_cpu_us` measures scheduled CPU time for the last sample, excluding
   sleep; `sample_elapsed_ms` includes firmware waits. `info_reads_total` should
   stay constant between metadata refreshes. EC transaction/sleep totals help
   distinguish live reads from controller wait time.
   Reports include AC before/after, interpreted activity, raw rate/state, and
   design/present voltage to investigate a discharging-on-AC report.

## ACPI integration and scope

The pinned MIT-licensed uACPI interpreter is in `third_party/uacpi`; its commit
is recorded in `UPSTREAM.txt`. Table loading and battery/EC discovery happen
before PCI device setup. AML runs only on the BSP; render code reads a published
snapshot. The host preserves access widths for SystemIO and PCI config accesses.
Embedded controllers use firmware `_CRS` I/O resources and bounded ACPI byte
transactions. A controller timeout disables that controller for the boot.
After a controller failure, battery firmware queries stop instead of repeatedly
logging AML errors. `/run/battery.txt` reports `ec_failed` and the failed EC
address/status; the tray reports unavailable readings. A wait always rechecks
the controller after waking, even when another task delayed rescheduling past
the timeout. This avoids rejecting a reply that arrived while the worker slept.

Unmatched machines use polling: the PIC SCI line stays masked, must be unclaimed,
and its dispatcher is polled, including during Global Lock waits. The validated
E470 profile additionally initializes its namespace, owns a deferred SCI IRQ9
observer and EC GPE 0x20, drains EC/HKEY events and rearms delivery after S3.
This does not provide general interrupt routing or initialization support for
other platforms. EC `_REG` connections are initialized before firmware use.
Firmware needing other initialization, GPIO/GenericSerialBus/SMBus regions,
non-PIC SCI routing, or nonzero PCI segments may report unavailable readings.
These are hardware compatibility limits, not reasons to guess EC offsets.

Future Surface SAM/SSAM support should provide battery and AC readings through
the same `battery::Pack`/`battery::Snapshot` model, keeping one tray and warning
policy. Implement transport, protocol, device discovery and battery events first;
do not assume Surface battery data will appear through standard ACPI methods.
The ACPI and SSAM providers must avoid counting the same physical pack twice.

## Automated checks

`make test-battery` runs sanitizer checks for units/capacity weighting, unknown
and removed packs, overflow, time estimates and warning hysteresis. `make
test-audio` retains the shared EC protocol/hotkey regression checks.

After `make iso`, run `python3 tests/qemu_battery_test.py` with `iasl` installed
(or set `IASL=/path/to/iasl`). The test boots a battery-free desktop and injects
a synthetic SSDT into a disposable RAM-only guest to exercise real AML evaluation,
AC changes, charge, removal/reinsertion, malformed readings, tray clicks and
warnings. This does not establish behavior on any physical laptop.
