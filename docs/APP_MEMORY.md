# Application memory

Native applications use ABI 25 explicit private allocation (syscall 238).
The loader still backs ELF data/BSS eagerly; moving maximum workspaces out of
BSS is what reduces empty-window RAM. Each process has a separate, bounded
192 MiB allocation range. Pages are zeroed, marked process-owned and reclaimed
with its address space. Existing ELF, window and GPU mappings are preserved.

Playback close also retires lazy Intel video backing. Runtime presentation
pairs and decode surfaces now own page spans, returned only after the existing
frame boundary plus VCS/RCS idle checks and zero job/token/owner/reader holds.
Collection handles one pair or one decode surface per frame, clears its GPU
bindings before returning pages and preserves the boot-tested pair/surfaces and
all uncertain DMA buffers. A producer restarting during collection remaps both
input/output buffers together. Steady playback performs no eviction/zeroing.
This supersedes the earlier pinned-video lifetime notes below.

The repeat tests now cover active work as well as empty windows:
`tests/qemu_playback_memory_test.py` closes real 720p video/audio during playback;
four software-path cycles settle at 70.69 MiB with no repeated PMM growth or
retained audio owners. The first use grows shared heap/DMA capacity; small
filesystem journal records remain accounted separately from process memory.
`tests/qemu_app_lifecycle_test.py` covers Settings wallpaper preview, image/text/
archive loading, selection/search, capture, music/video playback, Doom, Task
Manager, Glass Test, Extract ZIP and a console host on a disposable USB clone.
Its warmup accounts for shared icons/fonts/filesystem metadata, and repeated
cycles check that app closure does not accumulate image/player-sized storage.
Intel lifetime guards are tested with simulated frames, close/reopen, restart
during collection, lock/reader/engine pins, unmap failure and boot-pin retention;
physical E470 playback/close remains a required hardware check.

The shared physical allocator now coalesces adjacent returned spans and retains
short usable region tails when a larger contiguous request advances to another
region. Previously a small window could fragment a display-sized free range,
forcing subsequent native-resize backing to consume fresh bump RAM; skipped
tails also disappeared from free accounting. The regression first fails on the
old allocator, then verifies both-neighbor merging, excluded physical holes,
exact tail accounting and 128 small/expand/close cycles with no new bump use.
Concurrent allocation, heap-gap/reallocation, boot reclamation and GPU checks
pass. No active allocation is trimmed or moved.

Final 1080p CPU-only mixed-app audit: two complete work/close cycles across all
14 paths finish at 68.77 and 69.02 MiB. Physical free-list snapshots identify
every one of the additional 64 pages as belonging to the still-open Terminal:
its scrollback heap grows from 64 to 320 KiB as launch commands are printed.
There are zero other newly retained pages after warmup. This is separate from
the closed apps' workspaces. Three direct editor load/save/close cycles and
three document-launch cycles each return to the exact original physical-page
set, including an idle check. `--physical` on the lifecycle suite uses a shared
temporary guest-RAM backend to verify ownership, without copying guest RAM to
large snapshots. Evidence: `.storage-test/app-lifecycle-{current.json,physical.log}`,
`app-physical-ownership-check.log`, `terminal-history-accounting.log`, and
`physical-lifetime-{direct,document}.json`. E470 VCS/RCS testing remains separate.

## Audit

These are loader-backed **data + BSS**, in MiB, excluding code, window surfaces,
kernel caches and storage allocated after opening a document or starting a job.
The before column is the state after Video Player's initial lazy migration.

| Application | Before | After | Deferred storage |
| --- | ---: | ---: | --- |
| Settings | 48.885 | 0.885 | Image input, codec scratch and decoded pixels |
| Image Viewer | 48.135 | 0.135 | Image input, codec scratch and decoded pixels |
| Screenshot | 33.501 | 0.403 | Display-sized capture and preview pixels |
| Explorer | 28.240 | 2.033 | Selection/transfer slabs and ZIP creation entries |
| Notepad | 3.394 | 0.395 | Undo snapshots and text row layout |
| Archive Manager | 2.628 | 0.378 | ZIP directory and visible rows |
| Extract helper | 1.544 | 0.356 | ZIP directory |
| Doom | 24.572 | 0.572 | Game/runtime heap |
| Console host | 1.890 | 0.746 | Scrollback lines and colors |

The other bundled applications were audited too: Music Player 0.356 MiB,
File Search 0.299 MiB, Task Manager 0.177 MiB and Glass Test under 0.001 MiB.
Their small active I/O/model buffers remain bounded and ready. Video Player
retains 16.889 MiB, primarily FFmpeg transform tables; its large playback heap,
cache, frame queue and conversion/readback buffers already allocate on use.
Font/code tables and active console cells/transcript are retained. These are
not unused maximum document arenas.

## Allocation and responsiveness

`user/native_memory.h` provides a coalescing reusable heap and bounded typed
buffers. Metadata starts empty. Ordinary growth is rounded to 64 KiB and the
kernel hands off contended execution between 64 KiB of work. Freed blocks stay
available to the application, with adjacent spans coalesced. Workspaces keep
their capacity for reuse; physical pages return when the process exits.

Settings and Image Viewer retain the previous 48 MiB image-memory limit.
Explorer retains its 24 MiB slab limit and existing operation/selection bounds.
ZIP entries grow only while scanning a creation job; ZIP directory/row storage
is prepared when opening an archive. Notepad keeps 32 undo slots and the 64 KiB
document limit, allocating each snapshot to its actual size and growing layout
geometrically. Console retains the 500-line scrollback bound and grows it on
overflow, outside drawing. Doom retains its 24 MiB heap limit, using explicit
growth through the existing runtime variant.

Screenshot claims the snapshot and Escape routing immediately, then prepares
private capture/preview backing in steps of at most 256 KiB. Work/event processing
continues between steps. Cancellation releases the kernel capture even during
preparation. Capture pixels match display dimensions, up to the existing 8 MP
limit. A changed display that exceeds prepared capacity cancels safely. Reused
buffers do not allocate while dragging or encoding. The preview fits the actual
window with the capture's aspect ratio, including maximized windows. Resize
invalidates its cache and prepares any larger backing in 256 KiB steps, releasing
the obsolete preview first; resampling processes at most four rows / 16,384
pixels per step. Saved/cropped source pixels remain unchanged.

The kernel capture snapshot now owns a physical page range and returns it
directly on successful release. Window/overlay ranges return intact after frame
retirement, preserving contiguous reuse. A 1080p CPU-only capture/select/close
cycle formerly retained about 8 MiB of free kernel heap after exit; the new
three-cycle test settles at 69.08 MiB against a 67.57 MiB boot, with no growth
and no live capture/retirement ownership. See
`tests/qemu_screenshot_memory_test.py`.

Hardware testing then found additional retained publication/upload storage.
The compositor's two CPU publication snapshots now own physical page spans,
returned after the same frame retirement checks rather than left as free heap
capacity. Intel's four upload slots also own page spans: successful growth
replaces and frees the old span after remapping. Retiring a source only marks
matching uploads; frame-boundary collection clears their PPGTT leaves and frees
them after both fence/context completion and saved ring HEAD prove retirement.
The next submission invalidates the TLB before drawing. In-flight, failed or
quarantined work keeps its pages pinned. GPU context, command, scanout, video
and recovery storage keep their existing lifetimes. Other active sources retain
their cached uploads; there is no global flush on window close or runtime heap
trim.

The extended 1080p CPU-only regression boots at 67.59 MiB and returns to
67.59 MiB after each of three capture/select/maximize/restore/close cycles.
Preview dimensions grow from 632x356 to 1447x814; sampled cached and rendered
pixels match the frozen source at both sizes. Capture owner/pages and retired
queues are zero after close; live heap grows only 12,320 bytes of reusable UI
metadata. Evidence: `.storage-test/screenshot-retire-memory-qemu.log` and
`screenshot-memory-three-cycles.json`. Sanitized host checks cover 4K capture plus
fitted preview within the 64 MiB private heap and the same per-step limits.
These measurements do not validate Intel GPU timing or hardware RAM totals.

## Verification

`make test-app-memory` checks writable-data budgets for all bundled applications
and the console, along with ABI 25 manifests. Results are saved to
`.storage-test/app-memory-audit.json`. `make test-desktop-capture` includes lazy
heap growth, coalescing/reuse, failure preservation and screenshot preparation
budgets/cancellation. The existing image, Notepad, Explorer, archive, console
and Doom suites retain functional and timing/layout coverage.

`python3 tests/qemu_apps_memory_test.py` boots a private 1080p USB clone and
checks two launch/close cycles for six desktop apps. Empty Settings, Image
Viewer, Screenshot, Archive Manager and Explorer use no private workspace heap;
Notepad initially commits 64 KiB for layout. The measured launch increases are
8.47–11.40 MiB including window/loader costs. Boot is 67.59 MiB in this CPU-only
guest. End-of-cycle PMM totals are 69.76 and 72.00 MiB; freed kernel capacity
and shared resources remain included in the HUD. Evidence is
`.storage-test/apps-memory-current.json`.

Use the native Settings/Screenshot, image viewer, Explorer and Doom QEMU suites
to exercise real allocation after launch. QEMU does not establish Intel laptop
frame pacing or hardware GPU stability; retain E470 playback/capture/resize
validation for the rebuilt image.

The full native Settings/Screenshot save/overlay/reset/reboot suite passes,
including 2,656 changed pixels in the tested selection drag. Native Doom passes
gameplay, audio, save/load and close/relaunch with the growing 24 MiB heap.
Image Viewer passes Explorer launch, PNG/JPEG/failed-load preservation, zoom,
dialogs, resize and cached Start reopenings. Its three small-image reopen/close
cycles each allocate 4,640 KiB and leave zero residual PMM allocation after
closing, relative to the warmed baseline. Evidence: `.storage-test/apps-lazy-*`.
Two real Explorer processes also pass copy/cut/paste, Ctrl/Shift drag operations,
folder drops, Escape cancellation and clipboard survival after source closure.
