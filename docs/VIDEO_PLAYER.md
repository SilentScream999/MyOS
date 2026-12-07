# Video Player

Open Video Player from Start, or double-click an `.mp4` in Explorer. Ctrl+O
opens the shared file picker. Saved Explorer file associations still take
precedence. Video Player is installed as `/bin/video_player.wiz` on both the
recovery image and persistent root.

This first software-decoding milestone supports local MP4 with 8-bit H.264
YUV 4:2:0 (Baseline/Main/High, including B-frames), up to 1920x1080. Optional
AAC audio must be mono/stereo at 8-48 kHz. Start with 480p/720p clips; decoding
speed on physical hardware still needs measurement. Other MP4 codecs, 10-bit
video, surround output, subtitles and hardware video decoding are outside this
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
The private reusable runtime heap is capped at 96 MiB, individual library
allocations at 48 MiB, compressed packets at 4 MiB and decoded video queue at
eight source-resolution YUV420 frames (up to 1920x1080), plus one converted
source-resolution RGBA picture. Files are streamed, not loaded whole. Metadata
must fit the bounded heap; unusually large tables fail with an error.

Audio and video have independent demux/decode cursors, sharing eight 64 KiB
read-cache blocks. Underlying storage reads are capped at 16 KiB with yields
and queued-picture presentation between reads. Audio refill never requires
decoding through video or replacing future pictures. Playback starts after
the first picture, a short future-picture queue and about 250 ms of audio are ready; the steady audio target
is 300 ms, with priority refill before video work. Hardware commitment remains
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
