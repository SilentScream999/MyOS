# Laptop GPU stall findings

Source: first user-supplied `F:\bootlog.txt`, reviewed December 3, 2026.
These are hardware observations, not QEMU measurements. GPU frame-gap
logging is filtered; its 39 recorded gaps
are not a representative sample for calculating average FPS.

## CPU placement and allocation

- Four logical CPUs are online. The compositor migrated to logical CPU 1,
  APIC ID 2, with a separate physical core confirmed by topology detection.
  A CPU index is not an APIC ID or a physical core number.
- GPU launch records report a maximum heap critical section of 91 us.
- The same cumulative BSP gate-hold/compositor-wait peaks (17,562/17,560 us)
  appear from the first launch onward. A kernel stall still happened, but
  these lifetime peaks cannot attribute it to a later launch or frame.

## Remaining frame misses

| Frame | Observation | Consequence |
| --- | --- | --- |
| 10088, menu open | GPU ready at 18.994 ms, flip armed at 19.183 ms; repair phase 3.776 ms, menu replay 0.157 ms | Presented at 33.002 ms, missing a refresh |
| 10037 | Fallback phase 36.982 ms, repair phase 12.785 ms, GPU ready at 43.993 ms | Presented at 50.001 ms, three refreshes |
| 11279, menu open | No repairs/fallback; BCS wait 7.792 ms, RCS wait 7.888 ms, flip armed at 16.274 ms | Presented at 33.260 ms; little margin before vblank |

Phase durations can overlap and must not be summed as independent work.
For frame 10088, ready-to-resume delay is only 4 us. For frame 10037 it is
12 us. These examples point to GPU/repair deadline pressure rather than a long
delay dispatching a ready compositor. One-millisecond completion/presentation
polling also consumes margin: finishing or arming near a 16.67 ms refresh
boundary can miss a latch even when the application only reports a brief
58 FPS sample.

## Next performance work

1. Attribute gate stalls to the affected frame/operation instead of relying on
   cumulative maxima. Preserve the remaining 17.56 ms kernel-wait evidence.
2. Reduce retained-scene repair and full fallback work on layout changes.
3. Investigate batching BCS/RCS dependencies and deadline-aware completion/
   flip observation. Avoid increasing busy polling without measuring CPU cost.
4. Repeat the same laptop fullscreen Rainbow/transparent GPU test and compare
   per-frame timings. More CPU cores alone will not reduce GPU execution work.

## Implemented follow-up

- The dedicated compositor AP now halts on a 250 us one-shot local timer
  between BCS/RCS fence and display checks, releasing the kernel gate. This
  replaces the one-millisecond BSP sleep/deadline/IPI round trip. Existing
  completion, retirement and timeout checks remain authoritative. CPU-local
  clocks exclude the halt; task accounting is published after reacquiring the
  gate. BSP/single-core operation retains its one-millisecond sleep path.
- The experimental deferred-rebuild policy was withdrawn after the follow-up
  hardware log below. Layout changes again get the existing one-pass rebase
  without the new half-frame budget restriction; necessary full fallback
  completes in the current frame. No frame is deliberately discarded by the
  withdrawn policy. This applies to windowed and fullscreen scenes.
- A 128-entry gate-serialized ring records waits, holds and slow syscall wall
  intervals >=1 ms. With `GPU_FRAME_DIAGNOSTICS=1`, `GPU kernel stall:` records
  correlate these intervals with missed frames, CPU/PID and syscall number or
  gate-entry address. Syscall wall time includes preemption/I/O and is not
  exclusive gate ownership. Ordinary sleeps, stdin reads and child/console
  waits are omitted. Gate-entry addresses can be resolved against the exact
  `wyzar` binary using `addr2line -e wyzar ADDRESS`; hold PIDs describe the task
  at release, since gate ownership can span kernel task switches.

Hardware validation is still required for performance and CPU cost. Repeat
both overlapping windowed Rainbow/transparent GPU and fullscreen variants,
opening apps and toggling Start. Compare normal 250 us waiting with
`SMP_GPU_WAIT_US=0` (legacy one-millisecond path). More frequent timer wakeups
can increase AP interrupt cost even though the CPU halts between checks.

```sh
make iso GPU_FRAME_DIAGNOSTICS=1
# Comparison build:
make iso GPU_FRAME_DIAGNOSTICS=1 SMP_GPU_WAIT_US=0
```

Validation: the four-CPU AP timer self-test exercises halted waits and kernel
handoff; one-CPU and four-CPU legacy-wait regressions pass. Gate event recording
and ring wrap pass eight-owner ASan/UBSan and TSan checks. The mock GPU suite
passes windowed/fullscreen alpha pixels, popup/repair clips,
surface retirement and forced CPU fallback. Overlapping
app launch stress passes with 18 windows and intact heap headers/stacks.
None of these tests establishes Intel GPU throughput
or laptop CPU/interrupt cost.

## Follow-up hardware log and retry regression

The next submission replaced the same `F:\bootlog.txt` (1,565 lines). It confirms
250–280 us flip sleeps, with many ready-to-resume delays at 0–8 us. Launch
records report BSP gate-hold/compositor-wait peaks of 4.183/3.871 ms, compared
with 17.562/17.560 ms in the first submission. Heap peak is 29 us. These are
different sessions/workloads, so the comparison is descriptive, not a benchmark.

The retry policy regressed presentation under the tested scene: frames
1699, 1701, 1703 and many successors have ~66.7 ms front-to-front intervals,
11 ms repair phases and 44 ms full fallback phases. Two complete two-second
reporting windows contain only 30 presentations each (about 15 FPS), while
`sceneRetryTotal` keeps increasing; the session reaches 307 retries. Other
windows still show ~120 presentations per two seconds. The new policy could
alternate a discarded attempt with an expensive fallback, rather than give
the next attempt a cheaper complete scene.

Correction: remove deferred whole-scene rebuilding and the half-budget rebase
cutoff; preserve the successful 250 us timer waits and gate tracing. Add
`fallbackReason` to `GPU gap costs`:

- `prepare`: the retained snapshot could not be prepared.
- `layout`: layout/coverage changed again after revalidation.
- `alpha-repair`: the deferred alpha repair packet is no longer compatible.
- `popup-menu`: a popup/menu invalidated the completed retained scene.
- `draw-present`: retained drawing or presentation failed.

The log does not establish which predicate triggered every retry; the new
reason field avoids guessing from a cumulative counter. Mock damage-safety
checks did not reproduce the timed hardware retry cycle. Subsequent laptop
testing must verify that the 66.7 ms cycle is gone and measure remaining
33 ms GPU deadline misses.

The user clarified that the windows were stationary and opening Start restored
normal FPS. Source inspection and a regression test expose a relevant race:
retained preparation and scene repairs could capture publication A, while
revalidation sampled newer publication B after a GPU wait. `GpuDeferredAlpha`
correctly rejects the mismatched pointer/revision, even with unchanged geometry.
The discarded-frame policy amplified that rejection into repeated full rebuilds.

Correction also pins each window's published descriptor on its first read in
the compositor frame. Retained preparation, ordinary scene repair and
revalidation all use that descriptor until the next frame. The existing
`SYS_WIN_PUBLISH` retirement stamp already prevents its allocation from being
reused during that frame. A new publication and its damage remain available for
the next frame. Geometry/popup changes and real GPU failure still invalidate
or fall back normally; mutable legacy buffers gain no new atomicity guarantee.

A host regression updates a stationary client's pointer/revision between repair
and revalidation and checks repair-packet compatibility for the captured frame,
then observes the new source at the next epoch. A QEMU fixture exercises the
actual Window publication accessor with the same sequence, restoring the live
descriptor before the fixture allocation is freed. Existing pixel/upload tests
verify that a new publication is displayed on the next frame.

One late `Compositor stays on the BSP` message conflicts with the earlier
successful migration and CPU 1 gate records. It is not sufficient evidence
that the active renderer moved back to CPU 0; preserve it for follow-up rather
than infer placement from that message alone.

## USB insertion and window creation

On the i7-7500U, frame 7752 recorded 23.60 ms waiting for CPU 0's gate during
Kingston hotplug. The earlier capture has no interrupted instruction address.
Frame 7993 spent 12.24 ms in screen repairs during Explorer launch.

USB status printing used to shift the Boot Log text and rasterize its whole
backing for each line. Task creation prints through the same path. Text now
appends to a ring and the compositor updates the backing once per frame when
the client is exposed. Only exposed client rectangles enter the damage queue.
The root/hub change path still rearms input, but the first-frame invalidation
and compositor migration run only once. Catalog publication compares retained
title icons while both catalogs are alive before requesting title repairs.

For a hardware comparison build with `make iso GPU_FRAME_DIAGNOSTICS=1`.
With the two animated windows stationary, insert the drive, allow it to mount,
then open Explorer separately. Repeat with the windows overlapping and
fullscreen. Compare gate waits, repair time and observed flip intervals against
the two frames above. USB activity labels identify overlapping phases.
Timer handoffs from the BSP also record `interruptedRip` on the gate hold.
Resolve it with `addr2line -f -C -e wyzar ADDRESS` using the matching kernel.
The address identifies where the timer interrupted the owner at the handoff.

## Manual sizing, alpha recovery and the mount worker

The manual-size capture contains five reporting windows at 30 presentations
per second. In layout 2050212301390014256 the sampled Rainbow blit took
10.9 ms and the following transparent draw took 13.9 ms. Retained animation
was inactive. The planner now subtracts the two opaque HUD backgrounds using
the same sampled text and geometry as the HUD painter. The ordinary damage
path refreshes the text on both scanouts. Maximizing still hides the HUD.

Stable layouts can recover a rejected deferred alpha packet by repainting the
accepted rectangles with deferral disabled. The GPU alpha repair summary
reports this work as `localRects`. A disjoint repair that exceeds the batch
capacity can draw immediately while the pending rectangles retain their slot.

The two external-drive probes in frames 1617 and 5402 entered with IRQs masked.
The worker now enables interrupts before scanning, so the USB completion path
can sleep and the timer can hand the gate to the compositor. Compare
`irqEnabled`, compositor gate wait, `animationFrames`, GPU engine times and
flip intervals with the prior capture when repeating the laptop test.

For each launch, the three `maxGap` fields describe the interval selected by
`maxFlipUs`. The first interval starts at launch if the previous flip was
earlier. `maxGapSkippedLoops` counts completed compositor iterations without
a confirmed GPU flip. `maxGapRainVisibleSkips` counts the subset where the
window manager found exposed Rainbow client pixels. `maxGapRainAtFlip` is
the same visibility sample for the iteration that ended the gap (1 or 0,
or a dash if no GPU flip was recorded). Visibility is geometric and treats
translucent clients as potentially see-through. A long gap with zero skipped
loops can still include time spent waiting or between iterations.

### Window-opening drops and Glass Test

Small native-size opaque repairs of up to 16,384 pixels now use the CPU row
copier when composing into a hidden scanout with bounded damage. The
`cpuCopies` field on the GPU repair plan line counts those clips. To compare
runs, keep Rainbow and the transparent GPU Scaling Test at the same size,
open the same app, and compare repair time, BCS batches, and the longest
flip interval. Repeat with both windows maximized.

Run `run /bin/glass_test.wiz` to open a frosted pane. Space switches between
blur and ordinary transparency while preserving the tint. Test over moving
Rainbow and stationary text, then move, resize, and cover part of the pane.
The compositor reconstructs the backdrop before blurring it. The Intel
path reduces the visible pane twice using bilinear sampling, expands it
into the hidden scanout, then blends the app surface over it. The boot log
reports `GPU: direct glass blur readback PASSED (fused tint)` after comparing
transparent, half-alpha and opaque texels on both buffers, including a clipped
client. The final shader samples the blurred backdrop and the app at their
respective scales and writes their source-over result once. If tint readback
fails, the driver can use the separately verified blur and tint passes.
The cached CPU filter blends the app during its vertical pass. With GPU
presentation it seeds each hidden display buffer, then copies the regions
repainted since that particular buffer was last presented. Old cursor and
outline pixels are restored from the cached master.

Compare `fusedDraws`, `gpuBlurDraws`, `blurDraws`, total elapsed `blurUs`,
`masterCopyKiB` and flip intervals for the same window sizes. `blurUs` now
includes tinting on fused draws. A fullscreen animation can still change
every pixel. Pointer-only frames should stop copying the master after both
buffers are seeded, apart from restoring the overlay.

For a CPU-blur comparison on the same Intel laptop, build with
`make iso GPU_GLASS=0 GPU_FRAME_DIAGNOSTICS=1 PERSIST_DISK=wyzar-cpu-blur-usb.img`.
This selects the CPU filter while keeping GPU composition and presentation
available. In a blur-on interval, expect positive `blurDraws` and zero
`gpuBlurDraws`. The default build enables GPU blur when its hardware check passes.

On the i7-7500U, the small CPU pane took about 0.23 ms to blur and tint, while
copying the animated desktop took about 11.6 ms per frame. The staged CPU path
copies only the pane from the hidden display buffer into cached RAM, filters it,
then copies it back before higher windows draw. Both hidden buffers must pass a
pixel and guard readback at boot. The combined clipped window bounds must fit
within one quarter of the screen. Larger layouts use the cached master.

For the next laptop comparison, keep Rainbow animating and sample the same
small, manually enlarged, and maximized layouts in both builds. On the CPU
build check `CPU glass region readback PASSED`, then compare `CPU glass stage`
transfer KiB per draw, `masterCopyKiB`, and flip intervals. On the GPU build,
`GPU glass pass` reports elapsed time per half-size, quarter-size, and final
draw. `avgEngineUs` covers GPU start through final drain for validated samples.
Compare it with `avgWallUs`, which also includes submission and retirement.

### Glass frame diagnostics

Build with `GPU_FRAME_DIAGNOSTICS=1 GPU_WORKLOAD=1`. Capture each layout for
five seconds with Rainbow animating. Use the default glass size, enlarge it
by dragging an edge, then maximize it with the button. `GPU geometry` records
the visible stack, client bounds, source dimensions, glass flag, maximized
state, and last sizing gesture.

`Glass frame` selects the longest previous-latch-to-arm time in each observed
refresh class (one refresh or multiple refreshes) in a two-second sample.
Its wall-time spans run from the previous latch to the start of the frame,
first glass draw, end of the last glass draw, presentation entry, flip arm,
and observed latch. A dash means an endpoint was unavailable. `Glass work`
and `Glass traffic` share its frame number. CPU, engine wait, upload and draw
times overlap. Traffic counts logical command payload and submitted pixels.
Use `GPU present` for the frequency of missed refreshes.

On Intel hardware with verified fused glass, `GPU glass comparison` times
three shaders at boot on one hidden scanout. Each uses the same output area.
The solid draw measures constant-color rasterization and output. The bilinear
draw adds quarter-size backdrop sampling. The fused draw also samples a
320×200 tint and blends it. Compare the measured averages and check that
all three center-pixel readbacks passed for each shader. These controlled
differences include shader and caching effects. Live pass timings capture
the actual scene.

### Translucent windows over changing content

On the i7-7500U, a missed refresh with a 320×200 glass window spent
11.79 ms waiting for the Rainbow blit and 2.00 ms drawing glass. At
1920×978 even the constant-color shader took 18.94 ms of GPU time.

The compositor can now stream large native opaque client regions into the
hidden scanout at their position in the window stack. It uses the existing
CPU-versus-blitter boot test on both display buffers and requires a verified
twofold speedup. The same result governs cached glass presentation. A separate
test measures Rainbow into cached RAM. Both paths honor clipped source
rectangles and finish their stores before a higher window samples the pixels.
Scaled video continues through the texture renderer.

In matching layouts compare `backdropStreamKiB`, `bcsBeforeGlassUs`,
`preArmCpuUs`, and missed refresh counts. The GPU diagnostics now run the
same three boot shaders against a hidden display buffer and a separately
allocated offscreen target at the same dimensions, pitch, and GPU cache
policy. Each target and shader has its own readback and engine timings.

### Kaby Lake transparency driver test

GPU glass builds use the blitter for large translucent backdrops by default.
`GPU_BACKDROP_STREAM=1` enables the previous measured CPU streaming option.
CPU glass builds still default to that option.

The boot probe draws the same scaled, premultiplied layer with two render
target policies on the hidden scanouts. Both policies bypass LLC. The
candidate enables GPU L3 writeback. Every draw waits for render-target flush
and retirement. Readback checks sample the blended image, an area updated
through the CPU mapping, and an untouched border after a fresh blitter fill.
Both policies must pass all five checks and the candidate must reduce elapsed
draw time by at least one eighth before desktop scanout alpha draws use it.
Glass shaders keep their existing cache policy.

Compare the two `GPU alpha target` records, then compare the live blur-off
window's `GPU execution`, `GPU timeline`, and `GPU present` rows. The boot
records report requested and actual GT clocks sampled during outstanding draws.
A missing sample is printed as a dash. Clock decoding follows the
[i915 Gen9 frequency implementation](https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/gt/intel_rps.c.html).

### Kaby Lake render clock experiment

The preceding laptop run reported 100 MHz requested and 100 MHz actual in
both alpha tests. Both cache policies passed readback and took about 21 ms.
The clock probe reads the fused RPn, RP1 and RP0 values from the Kaby Lake
MCHBAR mirror. It tests RP1 when that exceeds the inherited request, otherwise
RP0 if higher. The probe rotates the inherited and raised requests on the same
uncached alpha draw across both hidden scanouts. The inherited L3 comparison
remains available. Every temporary request is read back and its original
register value restored after completion.

Compare `GPU GT limits` with the `GPU alpha target` rows for `policy=UC`.
Desktop use requires successful request and restoration on all five raised
draws, correct pixels, a measured clock increase, and at least a one-eighth
reduction in wall time against the selected inherited policy. Large blitter
and render submissions then hold the verified request only for their work.
In a desktop capture, `GPU live GT` reports the requested and actual clock
at the longest observed outstanding render wait in the sampled frame. Pair
its layout and interval with `GPU execution` and `GPU present`.

The laptop measured 21.09 ms at 100 MHz and 7.39 ms at 300 MHz for the
same alpha draw. Large Glass frames still spent around 14 ms in synchronous
blit and render work. The governor now uses the sum of those submission
times per compositor frame, excluding the wait for display refresh. Above
70% of the frame budget for two frames, or a whole budget in one frame,
it requests another 100 MHz up to the advertised maximum. Sixteen frames
below 50% lower the target by 50 MHz toward the qualified baseline.
An idle frame resets the target. Each submission restores its inherited
request as soon as it completes. On hardware, compare the requested and
actual clocks and the time from frame start to flip arm under steady load.

### Glass finish and software comparison

On laptop frame 1086, Glass completed at about 14.98 ms. The next 1.70 ms
elapsed before the presentation checks finished, followed by 15 µs to arm
the flip. Full taskbar repaints on a direct frame now blend into the cached
master and stream the completed rows to the hidden scanout. Compare the
`Glass finish` record with the same frame's `Glass frame` record to distinguish
the remaining layers, shell painting, lock wait, overlay setup and plane checks.

For a software comparison use `GPU=0 GPU_FRAME_DIAGNOSTICS=1`. Keep Rainbow
visible behind Glass and let each blur setting run for at least five seconds.
`Software compositor` reports the displayed FPS and total alpha, blur, scene
and presentation times over the sample. Repeat with manually enlarged windows
and the maximize button. The GPU build's Task Manager samples engine command
timestamps every frame while its GPU tab is open. Close the tab when comparing
performance runs that were recorded without the monitor.

### i7-7500U laptop results for build `a38c068`

The CPU-only compositor reported 60 FPS in all 20 sampling windows. Glass
over Rainbow reached a 1920 × 978 client area by both edge dragging and the
maximize button. Both sizes held 60 FPS with blur enabled and disabled.

The accelerated compositor recorded zero missed refreshes across 2,505 flip
intervals in 42.1 seconds of reporting windows. Sampled GPU clocks matched
requests from 100 to 500 MHz. The two timed taskbar repaints took 377 and
406 µs. Every sampled Glass finish reported a lock wait of 0 µs at the
log's resolution. On frames 5170 and 5311, the layers following Glass took
2.45 and 2.66 ms respectively, and both flips were armed over 4 ms before
the observed latch.
