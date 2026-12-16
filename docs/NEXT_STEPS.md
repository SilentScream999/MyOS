# Possible next moves

Current Wi-Fi implementation: ABI 41 moves connection ownership to wifi-service and supports
pairwise/group renewal, bounded reconnects, explicit shared-interface selection,
Network Settings and a taskbar status popup. The standalone bring-up entry is
retired. The E470 connected on 5 GHz channel 40 with automatic band selection
available for mesh networks. The firmware TPM query passed with only SHA-1
active and Secure Boot disabled. Kernel ACPI access remains restricted.
After the small fixes, revisit SHA-256, trusted boot and key release for unattended
cold boot. Keep credentials in RAM until that is ready.
Then add saved profiles, automatic connection and Forget to the existing picker. See [Wi-Fi](WIFI.md) for scope and testing.

Updated 2026-12-14. These are options, not a committed execution order or delivery
schedule. Implemented behavior belongs in the feature guides linked from
[README](../README.md); current architecture is in [AI_HANDOFF](AI_HANDOFF.md).

## Current checkpoint

- Hardware validation targets: ThinkPad E470 first, plus Surface Laptop 1,
  Surface Laptop 4, MSI B850 Plus Gaming WiFi
  motherboard and Acer Nitro 5 AN517-54. See [Hardware targets](HARDWARE_TARGETS.md)
  for inventory status and the shared-driver approach. No order is fixed for the
  additional machines.

- The physical E470 report confirms RTL8168GU initialization and a 1000 Mbps
  full-duplex link with no reported hardware errors/timeouts. DHCP/DNS/TCP and
  reconnect/reboot acceptance remain to be recorded. Raw diagnostics stay local;
  publish only sanitized technical outcomes.

- The owner reports that the subsequent E470 MSI/reset/Sleep-wake checks look
  correct, with three successful recoveries after several runs. Treat this as
  basic manual acceptance; extended transfers/stress/repeated power cycles remain
  follow-ups. ABI 31 now supplies saved UTC confirmation and bounded hardware
  random bytes; the owner confirmed the manual UTC/persistence/Sleep-wake tests.
  [HTTPS Download](HTTPS.md) now implements verified TLS 1.2/1.3, public CA trust,
  bounded streaming and cancellable GUI downloads. The owner subsequently
  confirmed the refreshed downloader works on the physical E470 (basic manual
  HTTPS/UI acceptance). Extended entropy-health/transfer and longer network
  stress checks remain follow-ups.
  The owner authorized E470 Wi-Fi work and supplied the actual WLAN identity:
  Intel 8265, `8086:24fd`, subsystem `8086:1130`, revision `88` (hex). A bounded
  boot wake/access probe and explicit INIT firmware/ALIVE test passed on hardware,
  including verified DMA shutdown. The owner confirmed the full NVM checkpoint
  passed on the E470: paging, essential reads, optional address-override fallback
  to factory registers and final metadata validation. The combined ABI 34
  calibration/operational/regulatory checkpoint passed on the physical E470 on
  2026-12-15. ABI 35 passive scanning, local results and final DMA shutdown also
  passed on the E470. The ABI 36 survey now selects actual firmware CA with
  matching firmware/NVM active permission on channels 1–11 and 20 MHz support.
  The ABI 37 management and ABI 38 masked local WPA2 trials passed on hardware.
  The ABI 39 encrypted DHCP/gateway-ARP trial also passed on the physical E470,
  including associated-MAC/quota setup and verified shutdown. Next integrate the
  persistent link, rekey and explicit shared-interface selection. Add credential
  saving immediately after Network Settings integration, as requested by the
  owner, before broader reliability testing/hardware expansion. Keep network names
  private. The user authorized
  continuing through scanning and secure association, with Canada and
  WPA2-Personal/AES-CCMP as the initial target.
  See [Wi-Fi bring-up](WIFI.md) for the current checkpoint and stages.

- The owner confirmed the suggested Network Settings checks work and accepted
  its appearance on 2026-12-14. Saved DHCP/static profiles, live status and
  asynchronous diagnostics are implemented; see [Networking](NETWORKING.md).
  The owner requested OS-wide Tab navigation as a follow-up, extending the
  Network page's keyboard navigation through shared controls and focus handling.

- Runtime wallpaper settings and the Screenshot tool are implemented. Settings
  includes preview, Fill/Fit/Stretch/Center, persistent runtime application and
  Explorer Set as wallpaper. Screenshot supports desktop capture, region
  selection on a frozen preview or dimmed desktop overlay and cancellable PNG saving. Image work is
  outside rendering and transfers/encoding/previews are bounded. Physical
  responsiveness and Intel capture validation remain follow-ups; see
  [Desktop tools](DESKTOP_TOOLS.md).

- A native Doomgeneric port is implemented with software rendering, keyboard and
  relative mouse capture, PCM effects/music and a separate IWAD. The owner
  confirms smooth fullscreen play, effects continuity and sampled GM music.
  Faster startup, concurrent app launches and shared audio are owner-confirmed.
  MP4 continuity, sharp resizing and fullscreen are owner-confirmed on ThinkPad;
  relative capture still needs physical retesting.
  See [Doom](DOOM.md) for game data, controls and remaining scope.

- Multicore compositor placement, per-logical-CPU/topology reporting and Task
  Manager performance views are implemented. General application scheduling
  across cores remains future work; see [MULTICORE_PLAN](MULTICORE_PLAN.md).
- Explorer supports batch selection, recursive transfers, cross-filesystem
  moves, conflict handling and recoverable Trash. These are no longer pending.
  Folders, Trash and search now use cancellable, globally sorted pages beyond
  the old 512-row cap, with selections retained across pages. Rubber-band
  selection, cancellable whole-folder/search selection beyond 512 items, larger
  operation plans and persistent folder favourites are implemented. Cross-window
  file clipboard and drag-and-drop now share the existing transfer engine.
  Sidebar targets, hover opening, destination scrolling, drag previews, saved
  sorting/Hidden settings and default apps are implemented. Details and responsive
  icon-grid views now share selection, navigation and drag geometry, with a saved
  view choice and default artwork for common file types. Open with uses
  the shared content-sized dialog style.
  See [EXPLORER](EXPLORER.md) for limits and partial-operation semantics.
- The tray audio icon uses bounded sizing for different taskbar sizes. Its
  scaling fix and audio checks passed owner hardware testing on 2026-12-06.
- Music Player includes seeking and repeat-one. Settings exposes system volume
  and mute. Playlists and additional audio formats remain future work.
- The i7-7500U accelerated build `a38c068` recorded zero missed refreshes across
  2,505 flip intervals in 42.1 seconds of reporting windows. CPU mode held
  60 FPS in all 20 recorded samples, including enlarged/maximized Glass over
  Rainbow. These results cover that run, not all hardware or workloads.
  See [GPU_STALL_FINDINGS](GPU_STALL_FINDINGS.md).
- Image Viewer filtering code is implemented: area filtering for reduction,
  bilinear enlargement and original pixels at 100%. Owner Image Viewer
  hardware testing passed on 2026-12-06.
- Notepad now includes find/replace, logical line numbers, go-to-line and page
  navigation. Explorer has an integrated recursive search bar and ZIP creation
  for single/multiple files and folders. File Search and a stored/Deflate ZIP
  Archive Manager are implemented. ZIP64 (while retaining normal ZIP32), archive
  Details/Test, grouped Notepad undo/redo and shared content-sized popups are
  complete. Ext4/RAMFS file/folder timestamps and parent-directory mtime updates
  are also implemented. These must not reappear as pending feature work;
  see [Notepad](NOTEPAD.md), [search](FILE_SEARCH.md) and
  [archives](ARCHIVE_MANAGER.md) for current bounds and verification.

## Storage performance deferred

Owner decision, 2026-12-06: upgrade the USB storage hardware before starting
transfer-speed optimization. Keep this work deferred until the new hardware is
available. Then measure raw sequential reads/writes, flush latency and Explorer
copies separately before choosing changes. Candidate improvements include bounded
batches of transfer work, reducing per-write open/close and flush overhead while
preserving durability, and USB transfer batching. Existing speed estimates are
targets, not measured WyzarOS hardware throughput.

## Candidate projects

The owner accepted E1M1 music, faster loading/concurrent launches and shared
audio/local IWAD discovery. Relative pointer capture and the native H.264/AAC
MP4 player are implemented. MP4 playback and resized/fullscreen UI are
owner-confirmed; relative capture and larger-video measurements remain follow-ups.

| Next move | First useful milestone | Scope / dependencies |
|---|---|---|
| Doom follow-up | Retest relative mouse capture on ThinkPad | Click during a level captures; Esc, focus loss and desktop menus release. Owner accepts fullscreen play, sampled GM music, concurrent loading and shared audio. See [Doom](DOOM.md). |
| MP4 playback follow-up | Measure larger sources and plan higher-resolution decoding | Owner confirms smooth external-drive playback and flawless resized/fullscreen UI on ThinkPad. H.264/AAC playback is capped at 1920x1080; measure 1080p bitrate/frame-rate limits before increasing resolution. Stop/close writes `/home/video-status.txt`. Other codecs, subtitles and hardware decoding remain separate. See [Video Player](VIDEO_PLAYER.md). |
| Hardware video decoding | Verify real Baseline MP4 playback on the E470 | Synthetic 720p and 1080p I/P sequences passed on hardware. The first runtime backend checks initial pictures against software and falls back automatically. Measure actual GPU use and timing in video-status.txt before expanding to CABAC, multiple references and B frames. |
| Expand networking | Keep Intel 8265 connected, then integrate it OS-wide | The E470 wake/access, INIT ALIVE, paging, essential NVM, factory-address fallback, metadata validation and DMA-shutdown checks passed on hardware. ABI 34 calibration, operational firmware and regulatory discovery passed on the E470 on 2026-12-15. ABI 35 passive scanning and private local results passed on the E470. The ABI 36 survey passed the CA regulatory gate on channels 1–11/20 MHz. ABI 37 management association passed on hardware. ABI 38 WPA2, key installation and clean shutdown passed on the E470. The ABI 39 private encrypted DHCP/gateway-ARP trial passed on the physical E470. Persistent-link/rekey and shared-interface integration are next, followed by Network Settings and then saved credentials, in the owner-requested order. Canada and AES/CCMP are the agreed initial target. Basic wired MSI/reset/Sleep-wake, UTC/persistence and HTTPS/UI are owner-accepted. See [Wi-Fi bring-up](WIFI.md), [HTTPS Download](HTTPS.md) and [Networking](NETWORKING.md). |
| Add Bluetooth | Discover and pair a device through one supported USB Bluetooth adapter, then support a keyboard or mouse | Large hardware/protocol project: USB HCI transport, controller initialization, discovery, pairing/bond storage, L2CAP and the selected HID profile. Bluetooth audio and broader Classic/BLE profile coverage are separate milestones. |
| Add SAM/SSAM support | Identify supported Surface Aggregator Module hardware and establish controller communication, then expose one useful device function | Owner-requested backlog item, 2026-12-07. Stage transport, protocol/event handling and device enumeration before battery, keyboard/touchpad or other model-specific integrations. Battery/AC should feed the shared battery model and tray, avoiding duplicate packs. Confirm hardware/model coverage before implementation. |
| Explore accelerated Mesa | An Intel Iris-rendered textured scene presented in a native window | Large, uncertain port. Start with a bounded feasibility sprint, not a fixed delivery promise. Pin a Mesa version and inventory the runtime/kernel interfaces it actually needs. |
| Port software Mesa | A software-rendered OpenGL demo in a native window | Medium-large runtime/platform port. Investigate Softpipe first; LLVMpipe adds LLVM/JIT and threading dependencies. This is an optional route, not a prerequisite for accelerated Mesa. |
| Hardware cursor | Cursor-plane pointer updates with software fallback | Medium hardware project: inspect active firmware display state, gate supported layouts and preserve rollback. |
| GPU completion interrupts | Fence/display completion notifications with measured wakeup and frame-pacing costs | Medium-large driver work; preserve authoritative completion, retirement and timeout checks. |
| General GPU buffer management | Owned GPU buffers with allocation, mapping, fences and safe release | Large foundation for application GPU access and Mesa; preserve the working compositor. |
| Harden apps and syscalls | Malformed ELF rejection without leaks, then pointer/window ownership enforcement | Several focused stages; see application hardening below. |
| Runtime clock settings | Persistent fixed UTC offset and tray updates without rebuilding | Small-medium first step; named zones/DST and UTC filesystem timestamps follow. |
| OS-wide Tab navigation | Shared Tab/Shift+Tab focus navigation across native apps, dialogs and desktop controls | Owner-requested follow-up, 2026-12-14. Extend the Network Settings behavior into shared controls: logical focus order, visible focus, skipping hidden/disabled controls, Enter/Space activation, and modal focus containment/restoration. Preserve intentional Tab use in editors and terminals. Roll out across the OS with keyboard-only workflow checks. |
| Desktop tools hardware verification | Test wallpaper changes and desktop/region PNG capture while Rainbow/video/audio run on E470 | Implemented with cached previews, bounded uploads/encoding and an Intel BCS capture copy. Measure frame pacing, capture latency and CPU use on hardware before calling it lag-free. See [Desktop tools](DESKTOP_TOOLS.md). |
| Laptop battery hardware verification | Test the implemented ACPI battery tray and polling backend on E470, then Acer Nitro 5 AN517-54 and Dell | Charge/AC status, removal, low/critical warnings and conservative time estimates are implemented. Verify physical EC/firmware behavior and E470 audio/Fn coexistence; save `/run/battery.txt`. General EC/GPE events and SAM/SSAM remain separate. See [Battery](BATTERY.md). |
| Broader CPU power management | Capability-based support and verified AC/battery profiles | Large hardware-dependent work; current startup correction is not a general governor. |
| Music Player improvements | Playlists, more audio formats or persistent mixer settings | Small-medium per feature; seeking and repeat-one already exist. |
| General multicore scheduling | Run ordinary applications across CPUs, then expose a userspace thread API | Finer subsystem locking, application scheduling/load balancing and separate process/thread lifetime rules remain after the implemented compositor migration. See [MULTICORE_PLAN](MULTICORE_PLAN.md). |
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

## Larger videos and hardware decoding

Owner-requested follow-up, 2026-12-07:

1. Measure 1080p30 and 1080p60 H.264/AAC on ThinkPad from external storage,
   including higher bitrates, long clips and large MP4 sample tables. Record
   CPU load, audio continuity, frame timing, memory use, seeking and shared
   Music Player behavior. Long files stream through bounded caches; metadata
   can still exceed the private heap. Keep the 1920x1080 cap until validated.
2. Investigate Intel hardware decode on the known Kaby Lake system. Intel's
   [media driver](https://github.com/intel/media-driver) supports Kaby Lake AVC
   through its dedicated video decoder. WyzarOS currently accelerates desktop
   composition/scaling, not bitstream decoding. Compare adapting the existing
   Intel media-driver stack with a narrow native backend; identify actual
   kernel, memory-management and runtime dependencies before choosing a port.
   Do not assume that OpenGL/Mesa support or an FFmpeg build flag supplies them.
3. Start with a known 1080p H.264 clip: submit bounded work, manage reference
   pictures and decoded surfaces, synchronize CPU/GPU access, compare against
   software reference output, and test malformed input, timeouts and cleanup.
   Integrate a capability-selected backend with software fallback. Later
   milestones can reduce surface copies and add GPU color conversion/scaling.
   Measure CPU/power/frame-time benefits on hardware before raising limits.

1440p/4K, HEVC, VP9 and other GPU generations remain later, separately validated
targets. No hardware-decoder implementation or delivery date is promised here.

## Useful application candidates

These extend the existing Explorer, Notepad, Image Viewer, Music Player, Settings
and Task Manager. The owner endorsed these suggestions for the backlog on
2026-12-06; they are planned options with no fixed execution order or next-release
commitment.

| App / extension | First useful milestone | Dependencies / limits |
|---|---|---|
| Calculator | Keyboard-friendly arithmetic, parentheses, history and copy/paste | Small standalone app; define numeric precision and error behavior. |
| Screenshot follow-up | Optional delayed capture, annotation or additional capture modes | Desktop/region PNG saving, Print Screen, a dimmed Win+Shift+S desktop selection overlay and cursor omission are implemented. The overlay caches one frozen frame and repairs outlines in bounded slices; verify hardware responsiveness. |
| Archive Manager expansion | Sorting/filtering, UTF-8 and larger entry counts | Details, cancellable Test archive, folder navigation, selected extraction, verified member opening/export, destination folder selection and streaming ZIP64 reading/creation are implemented. Temporary previews retain smaller RAM bounds. See the desktop-app backlog below. |
| File Search expansion | Content/type/wildcard/size/date filters and larger standalone result sets | Explorer integration is implemented. Standalone File Search still retains at most 1,024 matches; bounded paging/streaming is a separate follow-up. Share matching and default-app routing across entry points. |
| System information / diagnostics | Read-only hardware, driver and storage summary with exportable diagnostics | Extend existing telemetry; show unavailable values explicitly. Complements Task Manager's live performance views. |
| Settings expansion | Clock, input preferences and saved audio settings | Runtime wallpaper selection/placement is implemented. Explorer extension defaults already work; a central association editor and adoption by other launch paths remain follow-ups. |
| PDF reader | Open local PDFs, navigate pages and zoom | Larger renderer/runtime port; bound document memory and keep parsing outside the compositor. |
| Paint | Pencil, shapes, color selection and PNG save with basic undo | Reuse image decoding and native surfaces; add encoding, an editable canvas and bounded undo history. |
| Notepad expansion | Larger documents, line-ending controls and Unicode text | Find/replace, logical line numbers, go-to-line, Page Up/Down and 32-step grouped undo/redo are implemented. The existing 64 KiB/ASCII bounds remain. |
| Disk usage viewer | Folder sizes, sortable results and a simple space-usage chart | Cancellable traversal with partial/error reporting; begin read-only. |
| Network utility / downloader | Connection status, ping and downloading a file with progress | Requires networking; HTTPS adds TLS, certificate validation and a reliable civil clock. |
| Browser | Assess an existing engine port for modern websites, webmail and video sites | Owner-requested direction, 2026-12-14: sending email, YouTube and other video sites. Netflix and DRM-dependent playback are deferred. Start after stable Wi-Fi and automatic UTC synchronization. Assess runtime/process isolation, HTML/CSS/JavaScript, fonts, cookies/storage and streaming media support before choosing an engine. See browser milestones below. |
| Emulator / 3D model viewer | One emulator with software output, or a textured model viewer after Mesa | Choose and evaluate a specific port later. Some emulators can use native software surfaces; 3D viewers can exercise Mesa integration. |

Good early choices are Calculator for a compact app. Screenshot is implemented
for development and bug reports. Archive Manager, File Search and Notepad improvements are now
implemented; expand them as separate milestones. Doom and the MP4 player are
listed in the main project table above.

## Browser direction

The owner accepted assessing an existing browser engine for webmail, YouTube
and other video sites, and explicitly deferred Netflix. These are goals, not
implemented features or compatibility promises. Proposed sequence after stable
Wi-Fi and automatic UTC synchronization:

1. Assess maintained engines against the actual native runtime, memory,
   process/thread, graphics, networking and sandbox interfaces. Include ongoing
   security updates; an engine port alone does not establish service compatibility.
2. Bring up HTTPS navigation, HTML/CSS layout, JavaScript, input, fonts,
   cookies and persistent storage. Use a local test account/site first, then
   verify webmail login, reading, composing, sending and attachments.
3. Integrate browser streaming media, codecs and synchronized audio/video.
   Verify ordinary YouTube playback and a representative set of other video
   sites and embedded players: play/pause, seeking, volume, fullscreen and
   adaptive streaming where used. Select sites and codec/streaming test cases
   during engine assessment rather than assuming universal compatibility.
   Existing local MP4 playback is a useful foundation, not evidence of browser
   streaming support.

Netflix and other DRM-dependent playback are deferred; do not make Widevine
integration a prerequisite for the first browser milestones. Reassess that
separate platform dependency if the owner brings protected streaming back into
scope. Ordinary playback support does not establish protected-content support.

## Desktop-app follow-up

Explorer supports sorting, read-only recursive Properties, overflow-menu icons
and a reserved Eject button in external storage contexts. Common temporarily
unavailable commands stay dimmed; commands specific to another view or file type
are omitted from the toolbar/menu. Archive Manager supports folder navigation,
multi-selection and compact selected/all extraction.

Individual-member opening now uses verified RAMFS copies and Notepad Save As/export.
Both extraction flows offer a folder picker and remember the selected parent.
Properties totals are cancellable and report incomplete counts. Temporary cleanup
observes the detached viewer's lifetime while its browser remains open; active
copies survive closing the browser until reboot. The feature guides document
limits and partial results.

Remaining work, in suggested order rather than a delivery promise:

| Area | Next milestone | Boundaries / dependencies |
|---|---|---|
| Archive presentation | Sort/filter within archive folders and richer list columns | Details now shows sizes, ratio and member dates. Test archive verifies every member through a cancellable discard sink without writing files. |
| UTF-8 across apps | Unicode filenames, ZIP names and Notepad text | Font coverage, codepoint-safe caret/selection and matching, filesystem name rules and Unicode ZIP metadata. Current ASCII bounds remain. |
| More archive entries | Raise the current 4,096-entry application limit without scaling all memory with it | Bounded/paged indexing and efficient duplicate/path-conflict validation. ZIP64 alone does not remove our own entry limit. |
| Archive creation/editing options | Compression level/method, user-friendly estimates and explicit add/remove/rename operations | Preserve cancellation and safe publication; adding/removing/renaming members requires staged rewriting of the archive. |
| Archive interoperability | Additional formats, password encryption and split archives | Separate projects; choose maintained libraries and document exact supported methods. Encryption needs proper cryptography and password handling. |
| Explorer Properties metadata | Additional dates/attributes and allocated space | Recursive logical sizes, file/subfolder counts, progress, cancellation and partial-result reporting are implemented. Creation-date display, allocated-size accounting and richer metadata remain follow-ups. |
| Explorer large listings | Faster page acquisition and a userspace heap API | Globally sorted 512-row pages, whole-result selection and operation preparation now work beyond 512 selections. A shared 24 MiB BSS slab arena bounds memory; true on-demand allocation and a directory-iterator API remain follow-ups. Each page currently rescans its source. |
| Explorer browsing | Thumbnails, tabs and taskbar activation while dragging | Details/icon views and default file-type icons are implemented, along with cross-window transfers, sidebar/favourite/device targets, hover-to-open, destination edge scrolling and a drag preview. Automatic page changes and covered/minimized window activation remain follow-ups. Bound thumbnail decoding/cache and retain keyboard access. |
| Explorer preferences | Per-folder views and shared association management | Favourites, global starting sort/direction/Hidden settings and up to 32 extension defaults now persist. Open with supports built-in/custom apps, open once, remembered choice and reset. A central editor and shared default-app routing for File Search/other openers remain follow-ups. |
| Terminal usability | Output selection and copy, then richer text interaction | Input editing/clipboard support already exists; selecting terminal output is separate work. |
| Search filters | File type, wildcards, size/date and optional content matching | Both Explorer and standalone File Search should share matching semantics; content scanning needs encoding/binary limits and cancellation. Standalone results beyond 1,024 require their own bounded paging/streaming work. |
| Notepad editing | Larger documents, selectable line endings and a configurable wrap mode | Bounded 32-step grouped undo/redo, saved-version tracking and visual wrapping are implemented. Current 64 KiB/ASCII limits remain; preserve atomic saves and incremental paint budgets. Unicode is shared work above. |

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

Further app work includes Unicode, terminal output selection, shared default-app
routing/association management and extending undo to additional editors. Explorer
file associations and Notepad grouped undo/redo are already implemented. Recursive
copying, cross-volume moves and Trash restore are implemented; do not list them as new work. A general application SDK,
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

Owner report, 2026-12-06: Image Viewer testing, audio testing (including the
tray icon follow-up) and combined physical boot passed. These checks are closed
for the tested setup. The report does not specify a complete device/scenario
matrix; broader coverage below is optional regression work, not a failed test.

- Extended audio regression coverage can include fresh-boot E470 Fn keys without
  first running an audio command, including
  hold/release, FnLock and popup state. The firmware profile is narrowly gated;
  general ACPI HKEY/GPE dispatch and live jack routing remain future work.
- Dareu USB media keys are owner-confirmed. Broader tests include multiple
  keyboards, hub hotplug and unplugging a held volume key. Verify idle audio CPU
  after startup and after playback stops; the service sleeps on events when idle.
- Shared OS mixing is implemented; more formats and persistent volume settings remain separate features.
- Expand CPU support only with capability checks and per-system AC/battery,
  idle/load, thermal and responsiveness evidence; see
  [POWER_DIAGNOSTICS](POWER_DIAGNOSTICS.md) and README's support boundary.
- Beyond the passed combined physical boot check, broader regression coverage
  includes root selection, first-boot capacity setup, input during storage
  activity, file operations across reboot, app lifecycle and shutdown/restart
  with the boot disk present and removed. Include Intel laptop and Surface/USB-C
  setups; preserve saved files before reflashing.

Record physical results separately from host/QEMU tests. The latest GPU laptop
success and owner-confirmed checks do not establish coverage of every device
or storage, input and power scenario.
