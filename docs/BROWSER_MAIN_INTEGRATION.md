# Browser baseline in the main OS

The integration decision is to bring the current native WebKit browser and
its required OS changes into local main now. Continued OS development and
a possible fuller upstream WPE port can then proceed in smaller checkpoints.
The future WPE work is not a prerequisite for shipping this browser baseline.

## Included baseline

The regular OS image contains Browser, its desktop launcher and HTTPS link
handler, the matching restricted WebCore worker, fonts and codec notices.
Both initrd and persistent ext4 installation copy the worker to
/share/system/webcore-page.elf. Image upgrades retire the old webcontent and
webpaint system helpers while preserving user files and settings.

The source checkpoint includes the browser UI, network/input/media bridges,
CPU and page timing instrumentation, incremental document/resource loading,
and the supporting IPC, memory, network and frame-publication changes.
Local attachments and generated images remain outside Git.

Build 067 already established a normal-target candidate in QEMU, with a
roughly 116 MiB payload including a 68 MiB worker. The normal default root
is 256 MiB. Runtime networking and media do not require a WSL service, host
proxy or a test trust anchor.

## Build and update

Use the pinned WebKit/JSC toolchain environment documented in BROWSER.md.
After browser source changes, rebuild the matching worker with:

    make -j4 webcore-page-worker

For the normal image and ISO, preserving existing image data and settings:

    make -j4 iso

The default PERSIST_DISK is wyzar-usb.img; normal image refresh uses
--update-boot. FRESH=1 is reserved for a deliberately new disposable image.
Generated SDK/source caches and executables do not belong in Git.

## Integration checks

Run host checks for browser IPC/heaps/codecs, network, GPU frame publication,
platform clock, packages and storage preservation. Then test the normal
image in QEMU snapshots: desktop launch, HTTPS link launch, input and tabs,
Ethernet link-state presentation, idle CPU monitoring, media and existing OS
apps. Synthetic browser origins use disposable packages; they do not replace
production trust roots.

Upgrade checks must preserve user files, saved settings, profiles and
bookmarks. QEMU does not establish physical Wi-Fi/Ethernet, GPU or laptop
audio acceptance.

## Validation on main (2026-12-20)

The browser branch was fast-forwarded into local main through source
checkpoint ff5a149. The normal IMG and ISO were rebuilt with OPT=-O2 and
FRESH=0. Saved settings and the browser-profile file matched their pre-update
fingerprints; a synthetic ext4 upgrade also preserved profile bytes and
timestamps while replacing the worker and removing retired helpers.

Eighteen host targets were exercised: browser IPC/heap/private VM/media,
HTTPS, platform services, networking, GPU frame publication, CPU accounting,
kernel memory, package parsing, Explorer, app memory, syscall stacks,
boot timing and audio. The integration run exposed a stale Settings ABI
expectation and syscall stack-budget issues. Follow-up fixes retain the
original 1024-byte limit, handle an inlined dispatcher in optimized builds,
and keep the large publication buffers out of common dispatcher frames.
Both optimized and debug stack checks pass.

QEMU checks passed:
- Start-menu Browser discovery/launch, public HTTPS, tabs, bookmarks,
  history, request panels, CPU refresh and Ethernet disconnect/reconnect.
- Terminal HTTPS link handoff and active-page browser close/reopen.
- Exact package and worker bytes in initrd and persistent storage, plus
  Archive Manager and File Search launch/closure from the persistent root.
- Clock/entropy ABI, cold-boot confirmation, missing entropy, malformed
  profile fallback and diskless recovery.
- Real Settings static/DHCP apply, cold-boot restoration and no-NIC recovery.
- GUI file replacement and 32 staged FAT32 publications with intact kernel
  stack canaries.
- Moving H.264 video, loop/seek/native controls, combined AAC output,
  M4A/MP3/WAV clocks and ended events, CSP/CORS and canvas origin rules,
  with nonzero sound captured through the OS mixer and emulated HDA.
- Images, iframe input, asynchronous binary transfer/progress/Blob reads,
  abort/CORS, navigation connection handoff and GET/POST forms.

A settled public-page capture showed UI CPU 0.5% and page CPU 0.0%;
this is one QEMU observation, not a claim about busy websites. The normal
backing IMG stayed unchanged during QEMU snapshot/overlay tests.
The normal ZIP passed CRC validation and its embedded IMG matched the
refreshed standalone IMG. Pre-integration IMG and ZIP backups and detailed
logs remain in the ignored .storage-test/main-browser-integration directory.

## Known limits

Build 067's initial media supports H.264/AAC MP4, AAC M4A, MP3 and PCM16 WAV.
Synthetic QEMU checks passed moving video, loop/seek/native controls,
combined video/audio, captured HDA sound, CSP, denied and allowed CORS, and
canvas origin checks. See [media support](BROWSER_MEDIA.md).

GitHub's heading, signup controls and Octocat appeared by about 78 seconds.
Page CPU was still 54.6% at 108 seconds and reached roughly 91-98% while
scrolling. A 951 ms update spent 509 ms in layout/observers and 379 ms before
paint, versus 49 ms in raster painting. These remain performance issues.

GitHub's hero uses HEVC at 2560x1726 and its lower showcase uses AV1 at
3840x2070. Both download but exceed the initial codecs and 1080p limit;
their video regions remain unsupported. Google verification remains
unverified. Web Audio, MSE, DRM and full streaming-media support remain
unsupported, and WebCore rendering is still software based.

## Subsequent development

Continue ordinary OS development on main in small, tested commits.
Evaluate a fuller upstream WPE integration separately: first establish an
upstream baseline and a native single-view prototype, then migrate working
subsystems incrementally. Keep this browser and its regressions available
throughout that work. JavaScript execution and GPU acceleration need their
own measurement and implementation; changing platform APIs alone does not
establish a performance improvement.
