# Browser media

The native WebCore build enables HTML video/audio and registers a Wyzar
MediaPlayer backend. It reuses the pinned native H.264/AAC decoder, minimp3,
the native PCM resampler, and the OS mixer. Web Audio is separate and remains
disabled.

## Initial formats

| Container | Supported content |
| --- | --- |
| MP4 | H.264, 8-bit YUV 4:2:0, up to 1920 x 1080; optional mono/stereo AAC |
| M4A | Mono/stereo AAC |
| MP3 | Layer III, mono/stereo, 8–48 kHz; free-format streams are excluded |
| WAV | Little-endian RIFF, signed 16-bit PCM, mono/stereo, 8–48 kHz |

The backend implements play, pause, seek, duration, the playback clock, mute,
volume and ended notifications. A small control bar in WebCore's internal
shadow tree supplies play/pause, seeking and mute without external assets
or a polling timer. Physical mouse presses/releases use WebCore's event
handler, so audible playback receives a real user gesture. WebCore supplies the HTML API, autoplay
policy and loop behavior. Playback rates are currently limited to zero and
one. Silent or muted video does not open an audio stream. The initial audio
bridge supports one audible source per browser window; the OS still mixes
separate applications and browser windows.

This is file playback. HLS, DASH, Media Source Extensions, DRM,
WebM/Opus and Web Audio are outside this backend. Files must finish downloading
before the decoder opens them. Main HTML and binary network downloads retain
their existing incremental path.

## Boundaries and scheduling

The page worker has no direct audio, network, filesystem or GPU access. Its
network loader uses the existing broker, with separate media and CORS-media
request categories. CSP is checked by WebCore and the broker. Network media
redirects currently stay on their initial origin. Credentials are not sent.
Cross-origin video remains subject to canvas tainting.

Up to four media players retain at most 32 MiB of downloaded bytes each,
within the existing page-process heap limit. Codec allocation, dimensions,
track count and sample formats remain bounded. Decoding uses software in the
restricted page. Video and audio have separate demux cursors so a pending
picture does not overwrite queued sound. Hidden muted video does not request
continuous media ticks, and offscreen pictures are not continually decoded. The foreground scheduler services
media between browser turns. Long JavaScript or layout work can still delay
media refill; this backend does not establish smooth playback on busy pages.

Stereo signed 16-bit PCM is resampled to 48 kHz and sent in packets of at most
32 KiB. The browser validates packet sizes and ownership, writes through the
nonblocking OS mixer interface, and releases sound when the source or worker
is retired. Played PCM provides the clock when audio output is available.
Video images use immutable Cairo surfaces for painting.

## Live website limits

Build 067 was also checked against GitHub in the normal OS image. Its hero
uses HEVC at 2560x1726 and its lower showcase uses AV1 at 3840x2070. Both files
reached WebCore, but remain unsupported by this initial H.264/1080p backend.
The heading, signup controls and Octocat render; the video regions remain
blank. GitHub startup and scrolling also remain CPU intensive.

## Verification

`make test-browser-media` generates original synthetic clips and tests metadata,
decoded frames and finite PCM samples, seek, EOF and malformed input under
ASan/UBSan. It covers all four initial formats.

After building the page worker, run:

```sh
python3 tests/qemu_browser_media.py "$WEBCORE_BUILD"
```

The QEMU test uses temporary HTTPS origins and an HDA device with a WAV sink.
It checks video pixels, muted autoplay, pause/seek/resume, audio progression,
ended events, CORS, CSP, canvas taint and actual nonzero PCM in the sink. The
sink proves emulator output, not routing on a physical laptop.

Host ASan/UBSan decoder checks and HTTP/IPC/policy checks passed. The QEMU
media run passed moving H.264 pictures, muted autoplay, pause/seek/resume,
frame callbacks, looping, native unmute and combined H.264/AAC output,
canvas taint, AAC/MP3/PCM playback progression and ended
events, CSP, denied CORS and successful anonymous CORS with canvas reads. Audible play without a user gesture was refused;
a real mouse click then started playback. PCM WAV was started from the
built-in control bar. The finalized HDA WAV sink contained nonzero decoded
sound. This verifies emulator output, not physical laptop audio routing.
