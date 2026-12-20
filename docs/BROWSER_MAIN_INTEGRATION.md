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
