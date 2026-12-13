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
