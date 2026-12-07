# Music Player

Music Player is a native userspace app (`/bin/music_player.wiz`). Open it from
Start, run `run /bin/music_player.wiz`, or double-click an MP3 in Explorer.
Explorer's Open with menu also offers Music Player (M).

Use Open or Ctrl+O to choose an MP3 with the common file dialog. Playback starts
automatically. Space toggles pause/resume, S stops, and Play restarts the current
track after stopping or finishing. M toggles app mute; +/−, the mouse wheel,
and the draggable volume bar change this player's output only. The app level
is retained when stopping, opening another song, or replaying. Hardware volume
keys and the tray mixer control the independent system master level.

Click or drag the timeline to choose a playback position. Dragging previews the
destination time; releasing seeks there and preserves the paused state. The
timeline becomes available after an incremental MP3 header scan, including for
variable-bitrate files. Home restarts the track; R or the repeat icon toggles
repeat-one. Restart, stop and repeat sit beside the centered Play/Pause control.

The app supports MPEG Layer III mono/stereo at 8–48 kHz. It streams files through
a 64 KiB input buffer, skips ID3v2 metadata, and uses the existing minimp3 decoder
and continuous windowed-sinc resampler. Native 48 kHz playback bypasses
conversion when supported by the output. There is no whole-song allocation.
The seek index has bounded memory and restores decoder history before playing
from the chosen sample. The player shows elapsed/total time and audio format;
it does not provide playlists, cover art, or other audio formats.

Rendering uses NativeSurface, shared native vector controls, runtime UI fonts,
immutable WIN_PUBLISH snapshots and the desktop compositor's normal CPU/GPU
paths. Only dirty frames publish. The icon extends the existing geometric PNG
authoring system with a shaded navy record and warm play badge at all seven
theme sizes. The Open glyph aligns with its label; taskbar and popup speaker
icons use compact artwork while retaining their existing click targets.
The tray speaker scales with taskbar height (22 pixels at a 60-pixel taskbar,
44 at 120) with a 12-pixel minimum; the fixed-size popup keeps its 22-pixel icon.

The app owns a per-PID SYS_AUDIO PCM stream. ABI 12 adds partial nonblocking
writes, pause/resume preserving queued audio, queued-byte queries/start and
consumed-byte queries. These keep decoding/submission incremental so window and
picker events remain responsive. The audio service continues DMA and multimedia
keys independently; a paused stream has no periodic DMA deadline. The existing
`play <path.mp3>` console player remains available. Up to eight apps share the
OS output, so Music Player and Doom can play together. Brief device setup or
full-slot contention is retried on later UI ticks without discarding a frame.

ABI 13 adds owner-scoped stream volume/mute (SYS_AUDIO action 17). The worker
applies each app's gain/mute in software before summing; master attenuation is
applied once at the hardware DAC where supported, or at the final software output.
App pause, volume and mute take effect after the already-mixed hardware tail
(about 90 ms including one mixing block). Other apps continue; elapsed time counts only this
stream's actual played samples. A fully paused/idle system stops periodic audio
service after its tail drains.
Stream settings reset at open, and the player reapplies its retained app level.
Mouse-move events report held buttons so a release outside the client cancels
the slider drag on reentry.

Build and validate in WSL/Linux:

```sh
make test-music-player test-explorer test-audio test-wiz
make iso
python3 tests/qemu_mp3_test.py
python3 tests/qemu_music_player_test.py
python3 tests/qemu_volume_popup_test.py
```

The host app test uses the actual decoder and native renderer with a simulated
syscall backend. It checks partial writes, backpressure, pause/resume, drain,
cleanup, invalid data, variable-bitrate indexing, paused/backward/end seeks and
centered rendering at multiple sizes. It writes a preview under
`.storage-test/music-player.png`. The diskless QEMU GUI test checks real PCM
consumption, pause past the service deadline, an idle paused worker, the common
picker, resume, paused/active scrubbing, stop/replay and close cleanup. It builds
the current player package into a private test ISO. Physical sound and device
pause/resume still require a hardware check.

Verified on 2026-11-25 in Ubuntu WSL: sanitizer player/Explorer/audio/package
tests, the full ISO build, the diskless GUI suite and the existing console MP3
suite all passed. The GUI check caught status queries waking the paused audio
worker; counter snapshots now leave it asleep. The normal ISO and persistent
USB image were then refreshed with the tested app.
