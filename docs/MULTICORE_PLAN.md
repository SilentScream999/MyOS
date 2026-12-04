# Multicore and compositor plan

Goal: run the compositor on another physical core while applications execute
on the bootstrap CPU (BSP), with a working single-CPU fallback.

1. Complete: Limine AP startup, private GDT/TSS and exception stacks, GS-backed
   CPU-local task/syscall/accounting state, interrupt-driven idle and topology
   selection. Up to 32 logical CPUs can come online.
2. Complete: isolated parallel alpha pixel jobs and CPU-owned heap/PMM locks.
   Pixel jobs remain the fallback when compositor migration is disabled.
3. Complete for compositor migration: a FIFO kernel gate serializes shared
   scheduler, driver and GUI state; page-table locks and acknowledged kernel TLB
   shootdowns protect mapping changes. Permanent high-half PML4 links make new
   driver mappings visible in every address space.
4. Complete: late-boot migration of the existing compositor task (PID 1 and its
   saved stack) to the selected AP. BSP selection excludes pinned tasks. AP
   timer preemption yields kernel ownership to waiting CPUs, BSP deadlines wake
   the compositor with IPIs, and idle AP timers stay masked. A separate physical
   core is preferred over an SMT sibling; AP startup/calibration failure before
   activation keeps composition on the BSP.
5. Complete: measure per-CPU gate waits/holds, heap critical sections and frame
   intervals; move heap growth and realloc copying outside the heap metadata
   lock. Clear reserved pages with bulk stores in 64 KiB chunks, handing the
   gate to a waiting CPU between chunks only when the caller has IF=1.
6. Complete: per-logical-CPU usage and selectable Task Manager histories,
   compositor-core identification and per-process CPU placement (ABI 14).
   ABI 15 adds CPUID physical-core grouping, core/logical-processor counts,
   sibling/thread identification and CPU 0–N labels; unknown topology is explicit.
   The compositor AP also supports 250 us halted GPU waits without BSP timer
   wakeups; SMP_GPU_WAIT_US=0 restores ordinary one-millisecond sleeps.
7. Future: finer subsystem locks for concurrent kernel execution, general AP
   application scheduling/load balancing, then
   separate process/thread resources and userspace create/join/exit APIs.

Kernel ownership contract: ordinary interrupt/syscall entry acquires the gate;
return to userspace and scheduler idle release it. Ownership follows a CPU
across kernel task switches. Thus application code can run in parallel with the
compositor, while syscalls/interrupts and compositor kernel work take turns.
Timer boundaries also hand ownership to a queued compositor during BSP kernel
work, so a long syscall need not wait until its final return to userspace.
Existing interrupt-excluded regions remain indivisible. IRQ handlers for work
notifications and TLB acknowledgements use permanently mapped per-CPU control
storage outside the gate. Fatal NMI handling must never wait for the gate.

Lock order: gate -> heap, gate -> PMM, or gate -> page tables -> PMM. Heap growth
reserves/clears an unpublished extent before taking the heap metadata lock;
realloc retains caller ownership of both buffers while copying outside it.
Never acquire the
heap from PMM/page-table code, sleep with allocator/page-table locks held, or
allocate in NMI handlers. Bulk mapping changes batch their shootdown. A target
CPU flushes global and non-global translations and acknowledges before a remap
or unmap returns; IF=0 kernel-gate waiters service requests while polling, so
shootdowns do not deadlock behind kernel ownership. Userspace address spaces
still execute only on the BSP and retain local TLB invalidation.

Normal defaults are SMP=1, SMP_COMPOSITOR=1, SMP_SELF_TEST=0. The boot log reports
`[smp] Compositor task migrated to CPU:` and its CPU index. SMP_COMPOSITOR=0 keeps
AP startup/pixel workers but leaves the task on the BSP; SMP=0 omits Limine's MP
request entirely. Task Manager displays all online logical processors; select
a core above the graph to view its history. Its process CPU column identifies
the assigned logical CPU, and 100% in a process row means one logical processor.
The compositor row is therefore not a component of the CPU 0 graph after
migration. The desktop HUD still describes CPU 0. Published
client snapshots and frame-boundary surface retirement retain their existing
lifetime rules. Preparation, repair and revalidation pin the same publication
descriptor for the whole compositor frame; newer publications are sampled next
frame. Direct-mapped legacy surfaces do not provide atomic frame publication.

Verified: QEMU 1/2/4 CPUs and 2-core/4-thread topology, actual compositor placement
and progress while a userspace process continuously consumes the BSP, Ctrl+C,
CPU-local isolation, concurrent allocation, bidirectional remote remap/unmap acknowledgement
with IF=0, GS/DF/unmapped-user-stack entry and floating-point preservation.
The FIFO gate passed eight-owner ASan/UBSan and TSan tests, including ticket
wraparound. Mock GPU/render/presentation stress passed with 18 overlapping
windows, 20 tasks, intact heap headers and stack canaries. Scaled/fullscreen
pixels, retained repairs, presentation, surface retirement and forced CPU
fallback also passed with migration active. The normal-build Task Manager
profiling regression passed on four CPUs; explicit BSP-compositor and SMP=0
fallbacks passed. These tests do not
establish physical Intel GPU performance or x2APIC compatibility.

The user's i7-7500U reported four logical CPUs, a worker on another physical
core, and stable operation of the earlier CPU-local/allocator foundation.
Full compositor migration booted, but app/window launches still caused dropped
frames in the fullscreen Rainbow/transparent GPU workload. The allocation
changes below need laptop/GPU validation: boot,
window move/resize/close, sustained multitasking, music/input, idle, restart
and shutdown, with SMP_COMPOSITOR=0 and SMP=0 comparisons if anything regresses.

Reproduce in WSL/Linux (disposable test ISO, no persistent storage attached):

```sh
make test-kernel-gate test-physical-pages test-heap-regions test-cpu-mailbox test-alpha-renderer test-scheduler-deadline
make all SMP_SELF_TEST=1
python3 tests/qemu_smp_test.py
make all SMP_SELF_TEST=1 SMP_COMPOSITOR=0
python3 tests/qemu_smp_test.py --bsp-compositor --case 4
make all SMP=0 SMP_SELF_TEST=1
python3 tests/qemu_smp_test.py --disabled
make all # restore normal defaults
```

SMP_SELF_TEST additionally injects vector 2 on syscall GS transition windows
and uses a returning test NMI handler. Both are absent from normal builds.
Real asynchronous NMI delivery and write-combining scanout behavior need
hardware verification. Boot protocol: [Limine MP feature](https://github.com/Limine-Bootloader/limine-protocol/blob/trunk/PROTOCOL.md#mp-multiprocessor-feature).

## App/window launch stalls

The laptop report of dropped animation frames during launches exposed long
interrupt-excluded heap growth and realloc copies. A four-CPU QEMU run with the
mock GPU, Rainbow/alpha animation and eight overlapping app launches measured:

| Maximum during launch workload | Before | After |
| --- | ---: | ---: |
| BSP heap critical section | 13.293 ms | 0.073–0.282 ms |
| BSP kernel gate hold | 14.301 ms | 2.121–6.724 ms |
| Compositor gate wait | 1.568 ms | 0.500–1.299 ms |
| Frame start interval | 29.999 ms | 20.125–24.609 ms |

The after column spans two TCG runs, not physical GPU timings or latency
guarantees. All runs completed with 18 windows, 20 tasks, intact heap headers
and stacks. Host load and debugger stop/resume affect these timings.
The global gate remains: driver/GUI critical sections and retained-scene repair
can still delay a frame. General concurrent kernel execution is future work.

`g_cpu_stalls[32]` records count/total/maximum TSC ticks for gate wait, gate hold
and heap hold; `g_frame_intervals` records compositor frame-start intervals,
including normal cadence/sleep. Divide ticks by `tsc_hz` for seconds. Heap hold
excludes lock acquisition wait. Production counters require no diagnostic flag.
On the GPU RCS path, existing `GPU launch:` boot-log lines now include
`bspGatePeakUs`, `compositorWaitPeakUs`, and `heapPeakUs`. These are cumulative
peaks since compositor migration, not timings attributed to that one launch.
`GPU_FRAME_DIAGNOSTICS=1` additionally emits the existing per-frame GPU gap costs.

Reproduce the measured workload with a disposable ISO and four virtual CPUs:

```sh
make all 'CXX=clang++ -DGPU_COMPOSITOR_TEST -DGPU_RENDER_TEST -DGPU_PRESENT_TEST'
python3 tests/qemu_compositor_stress_test.py --cpus 4
make all # restore the real GPU backend
```

Hardware follow-up: rebuild the ISO, repeat fullscreen Rainbow behind the
fullscreen transparent GPU test while opening apps/windows, and compare the
new kernel peaks alongside `maxFlipUs` in the GPU launch log. A remaining long
flip with small kernel peaks points to scene repair/GPU/presentation work.

## Logical CPU accounting (ABI 14)

`SYS_CPU_INFO` (226) returns `CpuSnapshot`: online CPU indices, the compositor
flag, per-record TSC timestamp and cumulative idle ticks. A sequence protects
halt transitions, and snapshots include a halt still in progress without an
IPI to wake sleeping APs. The wake timestamp is taken inside the sequence
update so a concurrent reader cannot observe cumulative idle time regress.

`SYS_PROCESS_INFO` (218) preserves its existing layouts. Setting capacity bit
`PROCESS_INFO_WITH_PLACEMENT` requests a fifth `ProcessPlacement*` argument,
matching process snapshot order. Legacy calls ignore R8, which old binaries
may leave uninitialized. Usage reporting was introduced in ABI 14; the current
Task Manager uses ABI 15 for topology and requires ABI 16 for its GPU tab.
The CPU N labels describe logical processors, including SMT
siblings, not a count of physical cores.

The Task Manager overview shows live percentages for each logical CPU. Click
a CPU to select its history; arrows browse CPUs when they do not fit. Its
CPU column reports placement independently of the CPU % column. Kernel/Input
profiling still covers BSP PID 0 exclusively. CPU busy time includes spinning
for kernel ownership; per-task rows need not sum exactly to a core graph.

Validation: host sampling/rendering and concurrent halt snapshot tests under
ASan/UBSan, snapshot concurrency under TSan, and a real userspace syscall probe
in the one-/four-CPU QEMU regression. The probe checks process placement,
sleeping AP idle accumulation, pointer bounds and legacy R8 compatibility.

```sh
make test-task-manager test-cpu-snapshot test-wiz
make all SMP_SELF_TEST=1
python3 tests/qemu_smp_test.py --case 4
python3 tests/qemu_smp_test.py --case 1
make all
```

The FPS counter counts presentations over roughly one second. A brief 58 FPS
sample during a window/menu change does not identify a bottleneck by itself.
For a hardware trace, build `make iso GPU_FRAME_DIAGNOSTICS=1`, repeat the
fullscreen Rainbow/transparent GPU workload, and inspect `GPU frame gap`,
`GPU gap costs` and `GPU launch` log lines for kernel, repair and GPU waits.

## Physical cores and SMT (ABI 15)

`SYS_CPU_TOPOLOGY` (227) returns a separate `CpuTopology`, preserving the ABI 14
usage snapshot layout. CPUID-derived core keys group online logical CPUs;
compact core/thread numbers and sibling CPU masks do not assume firmware CPU
order or adjacent CPU indices. Task Manager shows `Cores` and `Logical
processors` separately, CPU 0–N tabs, and the selected CPU's core, thread and
sibling group below its history. The desktop HUD and Kernel/Input view use
the same logical CPU terminology. Counts describe online processors, not
disabled or offline hardware. Missing CPUID topology displays `Cores: unknown`.

Host tests cover interleaved SMT siblings and unknown topology; the real
userspace probe checks grouping and sibling masks. The QEMU SMT case asserts
two physical cores and four logical processors. See
[laptop GPU stall findings](GPU_STALL_FINDINGS.md) for the supplied boot log:
heap holds are small, but GPU/repair deadline misses and a cumulative kernel
gate-wait peak remain.
