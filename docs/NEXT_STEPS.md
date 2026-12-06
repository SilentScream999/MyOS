# Possible next moves

Updated 2026-12-05. These are options, not a committed execution order or delivery
schedule. Implemented behavior belongs in the feature guides linked from
[README](../README.md); current architecture is in [AI_HANDOFF](AI_HANDOFF.md).

## Current checkpoint

- Multicore compositor placement, per-logical-CPU/topology reporting and Task
  Manager performance views are implemented. General application scheduling
  across cores remains future work; see [MULTICORE_PLAN](MULTICORE_PLAN.md).
- Explorer supports batch selection, recursive transfers, cross-filesystem
  moves, conflict handling and recoverable Trash. These are no longer pending.
  See [EXPLORER](EXPLORER.md) for limits and partial-operation semantics.
- Music Player includes seeking and repeat-one. Settings exposes system volume
  and mute. Playlists and additional audio formats remain future work.
- The i7-7500U accelerated build `a38c068` recorded zero missed refreshes across
  2,505 flip intervals in 42.1 seconds of reporting windows. CPU mode held
  60 FPS in all 20 recorded samples, including enlarged/maximized Glass over
  Rainbow. These results cover that run, not all hardware or workloads.
  See [GPU_STALL_FINDINGS](GPU_STALL_FINDINGS.md).
- Image Viewer filtering changes are in progress: area filtering for reduction,
  bilinear enlargement and original pixels at 100%. The owner plans to test
  them on hardware; do not record that verification as complete.
- Notepad now includes find/replace, logical line numbers, go-to-line and page
  navigation. Explorer has an integrated recursive search bar and ZIP creation
  for single/multiple files and folders. File Search and a stored/Deflate ZIP
  Archive Manager are implemented;
  see [Notepad](NOTEPAD.md), [search](FILE_SEARCH.md) and
  [archives](ARCHIVE_MANAGER.md) for current bounds and verification.

## Candidate projects

| Next move | First useful milestone | Scope / dependencies |
|---|---|---|
| Port Doom | Software-rendered Doom in a native window, with keyboard/mouse, timing and PCM sound | Focused port; no Mesa dependency. Choose a source port and runtime adapter, and test with a redistributable or owner-provided WAD. |
| Add MP4 playback | Local H.264/AAC video with software decoding and synchronized PCM sound | Medium project: demuxing, decoder/runtime port, YUV-to-RGB conversion, timestamps and bounded queues. Start with known 480p/720p clips and measure throughput. |
| Add networking | Wired networking in QEMU with address configuration, ping and a basic TCP client | Large staged project: NIC driver, packet buffers, network stack and socket API. Start with one virtual NIC; add physical Ethernet, DHCP/DNS and Wi-Fi support in later stages. |
| Add Bluetooth | Discover and pair a device through one supported USB Bluetooth adapter, then support a keyboard or mouse | Large hardware/protocol project: USB HCI transport, controller initialization, discovery, pairing/bond storage, L2CAP and the selected HID profile. Bluetooth audio and broader Classic/BLE profile coverage are separate milestones. |
| Explore accelerated Mesa | An Intel Iris-rendered textured scene presented in a native window | Large, uncertain port. Start with a bounded feasibility sprint, not a fixed delivery promise. Pin a Mesa version and inventory the runtime/kernel interfaces it actually needs. |
| Port software Mesa | A software-rendered OpenGL demo in a native window | Medium-large runtime/platform port. Investigate Softpipe first; LLVMpipe adds LLVM/JIT and threading dependencies. This is an optional route, not a prerequisite for accelerated Mesa. |
| Hardware cursor | Cursor-plane pointer updates with software fallback | Medium hardware project: inspect active firmware display state, gate supported layouts and preserve rollback. |
| GPU completion interrupts | Fence/display completion notifications with measured wakeup and frame-pacing costs | Medium-large driver work; preserve authoritative completion, retirement and timeout checks. |
| General GPU buffer management | Owned GPU buffers with allocation, mapping, fences and safe release | Large foundation for application GPU access and Mesa; preserve the working compositor. |
| Harden apps and syscalls | Malformed ELF rejection without leaks, then pointer/window ownership enforcement | Several focused stages; see application hardening below. |
| Runtime clock settings | Persistent fixed UTC offset and tray updates without rebuilding | Small-medium first step; named zones/DST and UTC filesystem timestamps follow. |
| Wallpaper settings | Choose a PNG/JPEG in Settings, apply it immediately and retain the choice across reboot | Small-medium project building on existing decoding and `/etc/desktop.cfg`. Add preview, Fill/Fit/Stretch/Center modes and an Explorer Set as wallpaper action; load outside rendering and retain the current wallpaper if decoding or saving fails. Current selection takes effect on reboot and stretches to the display. |
| Broader CPU power management | Capability-based support and verified AC/battery profiles | Large hardware-dependent work; current startup correction is not a general governor. |
| Music Player improvements | Playlists, more audio formats or persistent mixer settings | Small-medium per feature; seeking and repeat-one already exist. |
| Finish Image Viewer filtering | Correct reduction/enlargement with acceptable large-image responsiveness | Small pending change; owner hardware testing is planned. |
| Maintain documentation | Keep handoff, feature guides, test evidence and pending work consistent | Ongoing; separate implemented behavior from proposals and physical verification. |

The first Mesa experiment can render offscreen and copy into existing window
surfaces. Zero-copy presentation, a new display stack and full OpenGL conformance
are separate milestones. Reuse the shader compiler and Intel driver where
practical; our compositor's specialized command path is not a general OpenGL API.
A one-week feasibility sprint is a possible investigation budget, not evidence
that the complete port will take a week. Inspect comparable OS ports before
committing to a kernel-interface strategy.

MP4 is a container, so support must name the codecs/profiles actually accepted.
OpenGL support does not supply video decoding. Hardware video decode requires
separate media-engine work; it is not required for the initial player.

## Useful application candidates

These extend the existing Explorer, Notepad, Image Viewer, Music Player, Settings
and Task Manager. They are optional projects, not requirements for the next release.

| App / extension | First useful milestone | Dependencies / limits |
|---|---|---|
| Calculator | Keyboard-friendly arithmetic, parentheses, history and copy/paste | Small standalone app; define numeric precision and error behavior. |
| Screenshot tool | Save the desktop or a selected region as PNG, with a save dialog | Add a bounded desktop capture API and PNG encoding; define whether capture includes the pointer. |
| Archive Manager expansion | Open individual members in apps, improve destination selection, then ZIP64 and UTF-8 | Folder navigation and selected extraction now supplement browsing/extract-all. ZIP32 streams members up to 2 GiB minus one byte. See the desktop-app backlog below. |
| File Search expansion | Search file contents or add optional wildcard matching | Cancellable recursive filename search, Explorer integration, paths and result opening are implemented. |
| System information / diagnostics | Read-only hardware, driver and storage summary with exportable diagnostics | Extend existing telemetry; show unavailable values explicitly. Complements Task Manager's live performance views. |
| Settings expansion | Wallpaper, clock, input preferences, file associations and saved audio settings | Add features incrementally with persistent settings and explicit runtime apply behavior. |
| PDF reader | Open local PDFs, navigate pages and zoom | Larger renderer/runtime port; bound document memory and keep parsing outside the compositor. |
| Paint | Pencil, shapes, color selection and PNG save with basic undo | Reuse image decoding and native surfaces; add encoding, an editable canvas and bounded undo history. |
| Notepad expansion | Multi-level undo and Unicode text | Find/replace, logical line numbers, go-to-line and Page Up/Down are implemented. The existing 64 KiB/ASCII bounds remain. |
| Disk usage viewer | Folder sizes, sortable results and a simple space-usage chart | Cancellable traversal with partial/error reporting; begin read-only. |
| Network utility / downloader | Connection status, ping and downloading a file with progress | Requires networking; HTTPS adds TLS, certificate validation and a reliable civil clock. |
| Browser | Explore a deliberately scoped web viewer or an existing engine port | Major separate project: networking, TLS, fonts/text, runtime compatibility and possibly JavaScript. Mesa alone does not provide a browser. |
| Emulator / 3D model viewer | One emulator with software output, or a textured model viewer after Mesa | Choose and evaluate a specific port later. Some emulators can use native software surfaces; 3D viewers can exercise Mesa integration. |

Good early choices are Calculator for a compact app, Screenshot for development
and bug reports. Archive Manager, File Search and Notepad improvements are now
implemented; expand them as separate milestones. Doom and the MP4 player are
listed in the main project table above.

## Desktop-app follow-up

The checkpoint pushed before this pass is `6c97b10`. This pass adds archive
folder navigation (including implied folders), multi-selection and selected
extraction through a compact confirmation dialog. Explorer gains sorting,
read-only Properties, overflow-menu icons and a reserved Eject button in external
storage contexts. Common temporarily unavailable commands stay dimmed; commands
specific to another view or file type are omitted from the toolbar/menu.

Remaining work, in suggested order rather than a delivery promise:

| Area | Next milestone | Boundaries / dependencies |
|---|---|---|
| Archive member opening | Double-click a member to extract a verified temporary copy and open its app | Define temporary lifetime, cleanup, unsupported types and whether edits are exported; archive contents must never change implicitly. Current files use Extract selected. |
| Archive destination UI | Browse for a destination folder; remember the last choice | Shared folder-picker mode; preserve the compact dialog and explicit confirmation. Current field accepts an existing absolute parent and creates a fresh archive-named folder. |
| Archive details and verification | Packed/unpacked sizes, ratio and dates; Test archive without writing | Reuse streaming decode/CRC with a discard sink, bounded work and cancellation; add sort/filter within archive folders. |
| UTF-8 across apps | Unicode filenames, ZIP names and Notepad text | Font coverage, codepoint-safe caret/selection and matching, filesystem name rules and Unicode ZIP metadata. Current ASCII bounds remain. |
| ZIP64 | Read and write large ZIPs using 64-bit sizes/offsets | Parse/write ZIP64 end records, locator and extra fields; widen counters, validate filesystem limits and boundary cases. Test archives from independent tools, including small members stored with ZIP64 metadata. |
| More archive entries | Raise the current 4,096-entry application limit without scaling all memory with it | Bounded/paged indexing and efficient duplicate/path-conflict validation. ZIP64 alone does not remove our own entry limit. |
| Archive creation options | Compression level/method and user-friendly estimates | Preserve cancellation and safe publication; adding/removing/renaming members requires staged rewriting of the archive. |
| Archive interoperability | Additional formats, password encryption and split archives | Separate projects; choose maintained libraries and document exact supported methods. Encryption needs proper cryptography and password handling. |
| Explorer Properties | Cancellable recursive folder/selection totals; richer metadata | Current Properties reports exact individual-file bytes, direct selected-file totals, modification time and volume capacity/free space where available. Folder contents are explicitly not counted. |
| Explorer large listings | Show/search past the 512-row display limit | Paging or virtual lists; current transfer traversal already exceeds the browser row limit. |
| Explorer browsing | Thumbnails, icon/list views, tabs and drag-and-drop | Bound thumbnail decoding/cache, define cross-window moves and conflict/cancel behavior. Keep keyboard access. |
| Explorer preferences | Saved favourites, remembered view/sort settings, configurable file associations | Persistent settings, missing-drive handling and an app picker. Current sort settings last for the window; Modified column appears in wide windows and Sort by date is always in More. |
| Search filters | File type, wildcards, size/date and optional content matching | Both Explorer and standalone File Search should share matching semantics; content scanning needs encoding/binary limits and cancellation. |
| Notepad editing | Multi-level undo/redo, larger documents, selectable line endings and word wrap | Current 64 KiB/ASCII and single-undo limits remain; preserve atomic saves and incremental paint budgets. Unicode is shared work above. |

## GPU follow-up and validation

Preserve the latest measured baseline before changing cursor, submission or
memory handling. Compare windowed and fullscreen Rainbow, transparent GPU test
and Glass with Start/picker transitions, moves, resizes and app launches.
Measure missed refreshes, CPU time, wakeups, requested/actual clocks and power;
steady FPS alone does not establish an efficiency improvement. Close Task
Manager's GPU tab when comparing runs captured without its monitoring overhead.

Other candidates include optional client double buffering/present acknowledgments,
GPU-rendered decorations/fonts/icons after profiling, and wider display support.
Keep bounded failures, buffer retirement, hardware readbacks and CPU fallback.
QEMU mock tests do not execute the physical Intel GPU. See
[GPU_DESKTOP_ROADMAP](GPU_DESKTOP_ROADMAP.md),
[GPU_STALL_FINDINGS](GPU_STALL_FINDINGS.md) and [TESTING](TESTING.md).

## Applications and API hardening

Validate ELF tables, segment bounds/overlap and entry points; honor permissions
and define W^X. Release allocations on every loader failure. Validate user
pointers, enforce window ownership and revoke live mappings on teardown.
Normal task reap already releases loader-owned pages and private page tables.
Keep the API's trusted-app boundary explicit until isolation is complete.

Further app work includes Unicode, terminal output selection, configurable file
associations and broader undo. Recursive copying, cross-volume moves and Trash
restore are implemented; do not list them as new work. A general application SDK,
argument/environment passing and dynamic linking remain separate projects.

## Storage and clock semantics

1. Stable volume identity and an explicit reconnect/recovery policy. External
   FAT32/exFAT eject is implemented; Trash restore follows mount-label changes,
   but that does not solve general boot-volume identity or root recovery.
2. Permissions/user identity, link semantics and runtime timezone/DST configuration.
   Ext4/RAMFS UTC timestamp tracking, parent-directory updates and preservation
   during image refresh/first-boot expansion are implemented; see [EXT4](EXT4.md).
3. Reclaimable vnode caches and deliberately validated broader ext4 profiles.
4. More asynchronous discovery/control probes to limit input stalls.
5. GPT and wider block commands, then NVMe/AHCI and installation. USB remains
   a permanent system-drive target using the same block/VFS interfaces.

Do not weaken journal barriers or silently redirect failed saves into RAM.
Reclaiming the first-boot disk seed and live resizing are separate from the
implemented replacement provisioning; see [EXT4](EXT4.md).

For clock settings, define RTC interpretation independently of display timezone
and preserve dual-boot behavior. Persist fixed offset first, then add named
zones/DST. Keep scheduling and uptime monotonic. Acceptance includes tray updates
without rebuilding, reboot persistence and date rollover. Filesystem UTC
conversion already has an explicit build-time RTC offset; runtime clock settings
should preserve that distinction and avoid rewriting historical timestamps.

## Audio, power and combined hardware checks

- Retest fresh-boot E470 Fn keys without first running an audio command, including
  hold/release, FnLock and popup state. The firmware profile is narrowly gated;
  general ACPI HKEY/GPE dispatch and live jack routing remain future work.
- Dareu USB media keys are owner-confirmed. Broader tests include multiple
  keyboards, hub hotplug and unplugging a held volume key. Verify idle audio CPU
  after startup and after playback stops; the service sleeps on events when idle.
- Add mixing, more formats and persistent volume settings as separate features.
  Verify the tray speaker icon at different resolutions and mute/volume states.
- Expand CPU support only with capability checks and per-system AC/battery,
  idle/load, thermal and responsiveness evidence; see
  [POWER_DIAGNOSTICS](POWER_DIAGNOSTICS.md) and README's support boundary.
- Retest boot/root selection, first-boot capacity setup, input during storage
  activity, file operations across reboot, app lifecycle and shutdown/restart
  with the boot disk present and removed. Include Intel laptop and Surface/USB-C
  setups; preserve saved files before reflashing.

Record physical results separately from host/QEMU tests. The latest GPU laptop
success does not close unrelated storage, input, audio or power verification.
