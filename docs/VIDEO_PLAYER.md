# Video Player

Open Video Player from Start, or double-click an `.mp4` in Explorer. Ctrl+O
opens the shared file picker. Saved Explorer file associations still take
precedence. Video Player is installed as `/bin/video_player.wiz` on both the
recovery image and persistent root.

The player supports local MP4 with 8-bit H.264
YUV 4:2:0 (Baseline/Main/High, including B-frames), up to 1920x1080. Optional
AAC audio must be mono/stereo at 8-48 kHz. Start with 480p/720p clips; decoding
speed on physical hardware still needs measurement. Other MP4 codecs, 10-bit
video, surround output and subtitles are outside this
milestone. Unsupported formats show an error in the player.

Space toggles pause/play; Left/Right seek five seconds, M mutes only this app
and S stops. Click the timeline to seek and the volume bar to set app volume.
Play after EOF restarts the video. The window starts at 800x520 and supports
native resizing down to 480x320. Controls and text redraw at the actual window
resolution, including when maximized. The image retains its aspect ratio,
keeps the original source detail and uses bilinear scaling instead of reducing
every source to 800x450. One-to-one display preserves exact converted pixels.

F, F11, the fullscreen button or a double-click on the picture enters/exits true
fullscreen. Escape restores the previous window size or maximized state. The
taskbar and title bar disappear; controls and cursor hide after a short idle
period during playback and return on interaction. Pausing keeps controls visible.
The redesigned header, transport bar and file-opening/error states share a dark
palette and native vector controls.

FFmpeg reads through custom bounded 32 KiB AVIO callbacks. It has no network
or file protocols, threads or host libc dependency. Decode, conversion and UI
work happen in userspace; kernel preemption keeps other applications runnable.
The private reusable runtime heap grows on explicit request in 64 KiB chunks,
up to 160 MiB including player frame/cache storage. Individual library
allocations at 48 MiB, compressed packets at 4 MiB and decoded video queue at
eight future YUV420 frames and the current one (up to 1920x1080), plus two source-resolution
RGBA buffers for the visible and next pictures. Storage buffering is capped at 8 MiB. Metadata
must fit the bounded heap; unusually large tables fail with an error.

An empty player does not allocate the runtime heap, read cache, YUV queue,
RGBA pair or NV12 readback scratch. The first clip commits the read cache;
its first decoded frame sizes the picture workspace to the source dimensions.
The queue depth and CPU fallback buffers stay available throughout playback.
Larger sources can grow that workspace; ordinary frames reuse it without
allocation. NV12 CPU readback scratch is allocated only when needed. Process
exit reclaims these private pages; Stop/EOF keep reusable capacity and the
retained picture to avoid repeated allocation during replay. Static BSS fell
from 166.4 MiB to 16.9 MiB; remaining FFmpeg transform tables are still backed
by the loader. The player requires ABI 25 (syscall 238), with no demand paging
or changes to GPU buffer ownership.

Cold 1080p CPU-only QEMU now measures 68.59 MiB before opening the player,
98.71 MiB with an empty player, and 71.43 MiB after closing it. A second launch
returns to the same open/closed totals. The empty process has zero committed
runtime heap and null cache/RGBA pointers. These are emulator measurements;
Intel upload caches and physical playback timing require laptop testing.
Reproduce with `python3 tests/qemu_video_memory_test.py`; results are saved in
`.storage-test/video-memory-current.json`.

Audio and video have independent demux/decode cursors, sharing 128 blocks of
64 KiB. Before playback, the player reads roughly one second ahead (512 KiB
to 4 MiB). A block taking at least 40 ms during startup expands the target to
4 MiB. The window starts at the video cursor, including after a seek. With five
or more queued pictures and adequate audio, the player fetches one 16 KiB
chunk per spare tick up to 4 MiB ahead. Both cursors can resume partial blocks.
FAT32 and exFAT retain one sequential read cursor per volume under the storage
lock and invalidate it on mutations. Reads remain capped at 16 KiB. Playback
can present queued pictures between reads. The report's `prefetch_bytes` is
included in `read_bytes`. `startup_ms` and `startup_bytes` cover initial media
preparation through clock release, excluding the file picker and file open.
Audio refill never requires
decoding through video or replacing future pictures. Playback starts after
the first picture, a short future-picture queue and about 250 ms of audio are ready; the steady audio target
is 300 ms, with a 200 ms reserve before video work. Below four queued pictures, video takes priority over further audio top-ups once the reserve is met. Hardware commitment remains
bounded by the shared mixer, so app pause/mute keep the same short hardware tail.
The display loop can publish at 60 fps and avoids per-pixel coordinate division
and redundant video-area clearing. If decoding falls behind, the codec can
skip non-reference pictures to catch up; this does not guarantee 60 fps on
every machine or source.
The pinned decoder now includes baseline x86-64 SSE2 routines. AVX and newer
register-state requirements remain disabled; the kernel's floating-point save
format is unchanged. NASM is required to rebuild these decoder sources.

AAC is converted from planar float to signed 16-bit stereo and resampled to
the shared 48 kHz mixer. Presentation timestamps follow the stream's actual
Played counter. Late video frames may be dropped; video-only files use the
monotonic clock. Pause retains queued sound, and seek closes only this app's
stream, flushes decoder state, seeks backward to a keyframe and discards preroll
before the requested position. Other sound apps retain their streams.

Stop, EOF and close save `/home/video-status.txt` with source dimensions,
observed frame spacing, decode/conversion/render times, published-frame gaps,
audio starvation and cache/I/O counters. No periodic diagnostic writes occur
during playback. Use the report to distinguish storage stalls from decode or
presentation limits on physical hardware.

Pinned sources and build rules live under `third_party/ffmpeg`,
`third_party/musl-math` and `user/video/video.mk`. The application is GPL-2.0+
and links the LGPL-2.1+ FFmpeg subset; musl notices are retained. Sources and
link rules permit rebuilding with modified libraries. Licenses ship inside
the package's data directory.

`make test-video` generates original 480p/720p High-profile B-frame clips with
a host FFmpeg/libx264 executable (`VIDEO_FFMPEG` can name it), checks decoded
pixels against the reference, AAC output, video-only playback, seeking and
malformed/unsupported containers. `python3 tests/qemu_video_test.py` exercises
native GUI playback and records shared AAC PCM in a private diskless guest.

The native 480p and 720p QEMU runs pass displayed frames, timestamp following,
pause, keyboard/timeline seeks, app mute, EOF/replay and close/idle cleanup.
Coherent frame/audio-clock snapshots measured 467/487 ms and 833/853 ms in
those runs. This establishes emulator behavior, not physical playback throughput.
Video-only playback passes the same controls using its monotonic clock.
The `--clip 720 --shared` run also plays Music Player concurrently and verifies
that closing Video Player leaves Music Player consuming PCM until separately
closed. All test fixtures and disk images are disposable; no physical drive is
written.

Before the UI/source-detail changes, native two-vCPU 720p60 continuity testing
passes with zero app audio starvation and a 75 ms maximum steady publication
gap. The separate compositor CPU matches the ThinkPad layout. This is not a
guarantee that every source frame is displayed: software emulation can be
CPU-limited. The owner confirms smooth external-drive playback on ThinkPad.
The owner subsequently reports the resizing, source-detail and fullscreen
changes are flawless on the ThinkPad. Higher-resolution/bitrate throughput
still needs measurement per source; the current decoder cap is 1920x1080.
Combined 480p/720p60-plus-Music-Player runs with source-detail rendering exceed
QEMU's startup AV-lag threshold (253/473 ms), despite no app audio starvation.
These emulated runs do not establish the new renderer's throughput on ThinkPad.

Host tests also check scaler pixels and bounds under ASan/UBSan, native-size
conversion, compact/fullscreen layouts and source-resolution queue retention.
`python3 tests/qemu_video_ui_test.py` checks opening/picker states, 720p source
retention, maximize/edge resize, fullscreen chrome/taskbar removal, Escape and
exact size restoration, controls/cursor auto-hide and audio cleanup.

## Intel video presentation

The E470 render engine (RCS) can scale a decoded picture and convert I420 to
BGRA in one draw, independently of the VCS decoder. On boot the driver draws
a 16 by 8 test pattern at twice its size into private memory. It checks the
interpolated edge and color channels for limited and full range BT.601 and
BT.709. Look for `GPU: Gen9 I420 conversion and bilinear scaling PASSED`.
The shader source is `src/drivers/gen9_video.asm`, assembled with Intel
`iga64 -a -p=9`. Each row of the generated header holds four little-endian
32-bit words. The batch specializes the color constants at submission.

On the staged path the player keeps its latest I420 picture for repainting. Syscall 235 snapshots
the planes and the bars and controls outside the fitted video rectangle.
At the frame boundary the compositor draws directly into a pinned window
snapshot. Opaque RCS draws can sample the same mapping by address and
revision. CPU publication keeps separate storage. The current surface and
any surface still referenced by the current compositor frame remain reserved
until retirement. Only the desktop submits RCS batches. Stale jobs are
discarded after a resize, close or newer publication. Four paired I420 and
BGRA surfaces, including 512 KiB per job for controls, use about 45.5 MiB
of pinned memory on the E470. Unverified hardware, odd source sizes and
canvases exceeding 1920 by 1080 use CPU presentation.

Boot allocates only the first presentation pair for shader verification. The
other three pairs are allocated by the publishing task when first needed.
Clearing hands off the kernel gate every 64 KiB; the compositor never allocates
or clears these buffers. PPGTT table structure is reserved at boot, and the
desktop installs each pair's leaf mappings before its first draw. Filling jobs
remain private across allocation, and window ownership/geometry is rechecked
afterward. Buffers remain backed throughout active playback, so steady playback
adds no allocation or trim cycle. Runtime pairs own physical page spans and can
return them after the last playback client closes; the boot verification pair
remains pinned. This defers about 34.1 MiB at boot.

The player paints the fullscreen panel, exit hint and central play button
into transparent patches of its canvas. Syscall 235 snapshots only their
intersections with the image. RCS blends each premultiplied BGRA patch
over the converted video before publishing the window. This also works with
staged I420. Pause, seek, Stop and EOF retain the displayed frame so repaints
need no CPU copy. Closing the player or replacing the file releases it.
If submission fails, the player redraws the controls after CPU scaling.

`rcs_queued` counts accepted submissions. `rcs_completed` counts finished
window publications, which may trail by a pending job at EOF. A control
redraw can submit the same picture twice. `rcs_busy` counts submissions
rejected by a full queue. While waiting, the player checks capacity every
two milliseconds before redrawing the controls. These checks do not count
as submissions. `rcs_error` is -1 when unavailable or rejected and -2 after
50 ms of continuous backpressure triggers CPU presentation. `published` counts frames
accepted by either publication path. Compare completion, timing and CPU
together. The player CPU figure excludes compositor work.

## Automatic Intel decoding

On the ThinkPad E470 (Intel 0x5916), a successful VCS0 boot self-test enables
an experimental path for progressive 8-bit 4:2:0 Baseline, Main and High AVC with one slice per
picture, I/P pictures, one reference, POC type 2 and default scaling matrices.
It accepts up to 1920x1080 visible pixels and 1 MiB per slice. The extended
path programs CABAC, CABAC initialization and High profile 8x8 transforms.
B pictures, weighted prediction, multiple references and custom scaling
matrices remain on FFmpeg. A profile label alone does not imply eligibility.
The E470 has confirmed Baseline 1080p30 and a 10-second High 1080p60
clip with split collection. All 600 frames were published, with 598 GPU
pictures after verification, 4 ms peak A/V lag and 282 ms startup. The
owner observed higher CPU usage. Retest the new sleep policy. The 32-second
scheduler test models 10 ms in flight, 2 ms collection, 4 ms preparation,
3 ms publishing and 1 ms per 16 KiB read. The split between engine time and
collection is an assumption. AAC and presentation timing stay in userspace.

FFmpeg parses each slice and maintains its normal reference pictures. The
first eligible IDR and P pictures are also decoded in software and compared
across all three coded planes. A mismatch, submission failure or lost
reference selects software for the rest of this open file. Seeking drops
the reference token. Only a fresh IDR can restart a hardware reference chain.
On a split-capable kernel, the player submits one picture, services the
display queue and collects the result before FFmpeg advances. It can prepare
the next RGBA image while VCS0 runs. Only a due picture may become visible.
Collection validates the caller, ticket and output pages, waits for the fence,
stops the ring and either returns a surface token or copies the tiled output. When the fence is pending,
the player sleeps for one scheduler tick outside the kernel lock and retries.
After 16 sleeps it uses the blocking collector with its normal timeout. An expired or abandoned job is
retired without copying to userspace. Older kernels use synchronous submission.

### Direct decode surfaces on the E470

When the GGTT and physical allocator have room, 16 decode surfaces can use about
47.8 MiB. Their GGTT addresses are reserved at boot, while only the two frames
needed by the existing non-adjacent prediction/readback checks are backed then
(slots 15 and 1, about 6 MiB). Each remaining frame is allocated by the decoder
on first use and stays pinned while referenced. This defers about 41.8 MiB. RCS maps each frame
independently at first draw, using page-table structure reserved at boot.
VCS0 writes Y-tiled NV12. RCS maps those same pages and samples
luma and interleaved chroma directly, using the coded height for the UV offset.
Boot checks a 1080p prediction from VCS0 and a scaled color pattern in all
four matrices. Look for 'GPU: Gen9 tiled NV12 direct sampling PASSED'.
If direct sampling is unavailable the player can still stage I420.

Runtime decode surfaces and presentation pairs now own page spans rather than
anonymous aligned kernel-heap allocations. Process exit retires user tokens
even when another producer holds the VCS lock; outstanding decoder tickets and
RCS reader pins remain intact. After window/frame retirement the compositor
returns at most one presentation pair or one decode surface per frame. It must
hold the VCS lock, observe no pending decoder ticket/prediction owner, confirm
VCS ring stop/disable and prior RCS fence/context/saved-HEAD retirement, and find
all presentation jobs free and surface tokens/owners/readers zero. It clears
PPGTT/GGTT bindings before free, invalidates source epochs and requires a TLB
invalidation on the next RCS submission. New producers reinstall a complete
input/output mapping pair. Boot decode slots 1/15, boot presentation slot 0,
contexts, commands, scanouts and uncertain/failure buffers remain pinned.
Allocation/zeroing stays in producers; steady playback buffers remain ready.

`tests/qemu_playback_memory_test.py` closes an active 720p video with audio,
checks repeated PMM/heap/owner accounting and uses a disposable 1080p USB clone.
CPU-only baseline/final runs plateau at about 70.7 MiB after first-use shared
capacity, with no repeated PMM growth and every audio owner released. QEMU does
not exercise the E470's VCS/RCS hardware. Sanitized GPU presentation tests
simulate 600 frames, repeated close/reopen and restart during collection,
engine/reader/producer/lock pins, unmap failures and boot-pin survival.

After IDR and P verification, FFmpeg and the queue retain process-owned
surface tokens. Syscall 235 pins a surface until the draw completes or is
discarded. The decoder also excludes the previous prediction reference from
reuse. CPU presentation can request a readback. A midstream software fallback restores the prediction
reference before FFmpeg decodes the next slice.

In the continuity report, `zero_copy_frames` counts direct decoder outputs,
`zero_copy_queued` counts accepted direct draws (including repaints), and
`zero_copy_readbacks` counts explicit CPU copies of retained surfaces.
`rcs_overlay_queued` counts accepted submissions with at least one control
patch. To exercise it, move the pointer during fullscreen playback, pause
and resume. On the direct path this counter should rise while readbacks
stay at zero. The two initial comparisons use the staged path. For a repeatable test,
play the same 1080p60 clip without seeking or moving the pointer and compare
these counters, RCS completions, late drops and player CPU time.

After Stop, EOF or close, inspect `/home/video-status.txt`. A positive
`vcs_frames` counts pictures supplied by hardware after comparison.
`vcs_verified_mask` uses bit 0 for IDR and bit 1 for P. A value of 3 means
both matched. `vcs_fallback` is zero when no error was recorded (including
ineligible streams), -1 for unavailable hardware, -2 invalid request, -3
busy, -4 lost reference, -5 engine failure, -6 software verification error,
-7 pixel mismatch, -8 allocation failure, -9 Intel decoder error flags,
and -10 for sustained lateness. After three consecutive pictures more than
100 ms behind the playback clock during hardware playback, the player keeps
the current references and continues in software for the rest of the clip.
Storage stalls can also trigger this policy. `max_vcs_submit_ms` reports the
maximum combined time in submission and collection, excluding the intervening
display work. `max_vcs_collect_ms` includes any residual fence wait plus
readback. `vcs_split_jobs` counts collection attempts and `vcs_work_ms`
accumulates elapsed time between calls. `prepared_frames` and
`overlap_publishes` count preparation and successful publication operations
in that interval. These counters do not measure the GPU completion instant.

`vcs_wait_sleeps` and `vcs_wait_ms` count scheduler sleeps and elapsed
sleep time while waiting for the GPU. Collection wall time includes sleeps.
`player_cpu_permille` measures CPU cycles charged to the player per thousand
elapsed cycles from the latest playback start or seek until EOF, stop or
close. A value of 250 means 25% of one logical CPU. A value of -1 means no
sample was available. Pauses count toward elapsed time. Compare uninterrupted
runs in the same window mode. Compositor and audio worker time is separate.
