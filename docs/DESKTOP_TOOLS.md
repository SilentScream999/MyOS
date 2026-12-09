# Wallpaper settings and screenshots

Open **Settings > Wallpaper** to choose a PNG/JPEG, preview Fill, Fit, Stretch
or Center, and apply it immediately. The choice is saved for the next boot.
Explorer's image context menu also has **Set as wallpaper...**, which opens
Settings with that image selected; Apply commits the choice. Sound controls
remain on the Sound page.
Settings uses a category sidebar, separate Wallpaper/Sound pages, grouped cards,
an image-placement selector and a primary Apply action. Sound supports a
draggable volume slider, step buttons and mute. Ctrl+1 opens Wallpaper and Ctrl+2
opens Sound. The layout supports resizing down to 720x560; previews remain cached.
**Reset to default** restores the bundled wallpaper with its original Stretch
placement and saves that choice immediately. Loading/conversion/upload remain
bounded; failure keeps the current desktop wallpaper.

Images are limited to 8 MiB encoded and 4 MP decoded, matching the existing
Image Viewer. The selected file must remain available at its saved path for
the next boot. Loading/decoding, cancellation or settings-write failure keeps
the current wallpaper. `/etc/desktop.cfg` contains the absolute image path and
a second line (`fill`, `fit`, `stretch` or `center`). Existing path-only configs
keep their original Stretch behavior. Legacy WRAW assets remain supported at
boot. Missing/corrupt boot images fall back to the generated background.

Open **Screenshot** from Start, `run /bin/screenshot.wiz`, **Print Screen**, or
**Win+Shift+S**. Print Screen opens/focuses the tool. Win+Shift+S directly starts
a dimmed desktop selection overlay, launching Screenshot if needed. The global
shortcuts use the desktop launcher queue without filesystem work in input handling. Capture desktop
(Ctrl+N) briefly hides the tool, takes a snapshot and restores it. The pointer
is omitted in both software and hardware cursor modes. Drag on the frozen
preview to select a region, or choose Clear region to save the full image.
Save PNG (Ctrl+S) opens the shared save dialog. PNG is appended when needed;
existing destinations require confirmation. Escape cancels active work or
clears the selection. Capture supports displays up to 8 MP, including 3840x2160.

## Desktop selection overlay

Press Win+Shift+S, drag a rectangle on the dimmed desktop and release. Screenshot
opens with that region selected; Save PNG saves the original, undimmed pixels.
Escape or right-click dismisses selection. Losing focus or opening another
desktop popup also cancels it. A shortcut-created tool closes on cancellation;
an existing tool is restored. Zero-area clicks leave selection active.
The desktop overlay shares the native fullscreen-window limit of 3840x2160.

The overlay uses one frozen capture. Its hidden surface is prepared in
16,384-pixel slices before display, without briefly showing a blank fullscreen
window. The background stays dim throughout selection. Dragging repairs only
the old/new two-pixel rectangle outlines, with a maximum 16,384 pixels processed
per work step. Pointer movement is coalesced between steps, and partial window
damage avoids publishing a new full-screen bitmap per move. The captured pixels
remain unchanged; PNG work starts only when saving. The opaque fullscreen
overlay also covers animated desktop clients while selecting.

## Responsiveness and ownership

Neither feature does image decoding, scaling, PNG encoding or filesystem I/O
inside rendering. Settings uploads at most four rows / 64 KiB per iteration,
sleeping between iterations. A completed wallpaper is published only at the
compositor's next frame boundary; its old buffer is then released. Saving the
configuration uses the existing atomic replacement API before publication.
Both apps build previews in four-row slices and reuse the cached result.

Screenshot takes one copy of the finished scene before cursor overlays. The
supported Intel presentation path uses the existing fenced BCS copy into an
owned RAM buffer rather than reading the uncached scanout on the CPU. The CPU
fallback copies the composed RAM scene once. The compositor does not rerender
the scene for capture. User transfers are capped at 64 KiB and require an owned
window and mapped user pages. Only one capture/upload can be outstanding.
Closing or cancelling releases work; an in-flight capture is retired safely.
A failed GPU copy keeps its DMA destination pinned and refuses further capture
instead of freeing memory that the engine might still write.

PNG saving uses RGB Sub filtering, a bounded fixed-Huffman Deflate encoder,
8 KiB input steps and 2 ms sleeps. Output is buffered into 64 KiB writes to a
temporary file in the destination directory, synced, then atomically published.
Cancel/write/publish failure removes staging and preserves the destination.
There is no continuous capture or background encoding while idle.

These bounds reduce bursts and frame interference; they are not a guarantee
of zero CPU usage or a measured hardware latency ceiling. Decoding a large
image, the one-shot scene copy, allocation and slow storage still cost time.
Physical Intel capture timing, frame pacing, audio continuity and Task Manager
CPU readings should be checked on the E470 with Rainbow/video running before
claiming no visible lag. QEMU does not execute the physical Intel copy path.

## Boot RAM accounting

The desktop RAM HUD reports physical pages allocated from the PMM, including
free space retained inside kernel heap arenas. `kfree` coalesces blocks for
reuse. After the disk shell starts and recovery retires, a one-shot cleanup
returns whole pages inside free heap blocks to the PMM, leaving about 4 MiB
free for normal desktop allocations. Heap headers and live allocations remain
owned, including all pinned GPU buffers. Returned spans can back contiguous
heap growth as well as individual pages; clearing stays outside allocator
locks. Recovery RAM remains intact on a fallback boot. The HUD figure is not
the same as live heap payload bytes.

During the Settings/Screenshot push review, a cold 1920x1080 CPU-mode QEMU USB
boot reported 131.95 MiB PMM allocation: 117.14 MiB heap reservation, 49.75 MiB
live heap payload and 67.21 MiB free heap capacity. No Settings/Screenshot app
was running; capture/upload owners were zero and recovery was retired. Evidence:
`.storage-test/settings-screenshot-boot-ram.log`. These are emulator measurements,
not a decomposition of the owner's reported 225 MiB E470 hardware boot.

With boot heap reclamation, the same cold 1080p CPU boot reports 68.74 MiB
PMM allocation, 53.92 MiB heap reservation, 49.75 MiB live heap payload and
4.00 MiB free heap capacity: 63.21 MiB less allocated RAM. Evidence:
`.storage-test/boot-memory-current.json` and `tests/qemu_boot_memory_test.py`.

The E470's Kaby Lake GPU path previously allocated about 56.1 MiB for its
AVC probe and 16-surface video pool when GGTT capacity permitted. It now backs
only the two decode frames required by the existing boot verification, and
one of four presentation pairs. The remaining video buffers are allocated on
first use, deferring about 76 MiB total. It also pins two
scanouts, recovery/render targets and boot verification allocations. Each
1920x1080 32-bit surface is about 7.91 MiB (before pitch/alignment overhead).
The 64 MiB GGTT source window is address-space reservation, not an unconditional
64 MiB RAM allocation. GPU contexts, boot test targets, scanouts and recovery
buffers remain pinned, including on uncertain GPU retirement. Physical Intel
playback/startup and frame pacing still require hardware validation.

Settings' 48 MiB arena and Screenshot's 32 MiB capture array belong to their
application ELF BSS; the loader allocates them when those apps launch, not merely
because their packages are installed. Extra window/preview buffers apply then.
Compared with battery commit `6db8c1b`, the kernel text/data/BSS total increases
by 10,032 bytes, including only 368 bytes of additional BSS. The feature therefore
does not add those application arenas to cold-boot RAM usage.

## Verification

`make test-desktop-capture` exercises ownership, bounds, publication/lifetime,
decode failures, Settings save/cancel, region geometry, screenshot cancellation,
failed writes/publication and exact PNG checksums/pixels using independent zlib
decoding. `python3 tests/check_syscall_stack.py` checks the dispatch stack budget.

After rebuilding images, `python3 tests/qemu_desktop_capture_test.py` uses a
disposable USB clone to exercise the real Settings/Screenshot UI, saved
wallpaper restoration, full/region PNGs and exclusion of the screenshot window.
The original USB image is never modified by this test.

ABI 24 extends syscall 237 with screenshot request delivery, hidden owned
tool/overlay creation and show/focus queries. Escape is routed to the hidden
tool while capture/dimming is being prepared. ABI 23 introduced the desktop interface. Wallpaper
pixels are prepared by userspace; no user pointers are retained across calls.
Capture buffers remain kernel owned until bounded reads finish or the owner
releases/closes them.
