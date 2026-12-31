# WyzarOS

A hobby x86-64 operating system with a C++ kernel, C userspace and
[Limine](https://github.com/limine-bootloader/limine) boot. It has a framebuffer
desktop, preemptive tasks, native ELF applications and persistent USB storage.
The long-term target is a Windows-like, GPU-composited desktop.

The [Start menu](docs/START_MENU.md) supports a growing app catalog, scrolling
and page navigation. Its Power flyout groups Sleep, Shut down and Restart.

Settings [AboutOS](docs/ABOUT_OS.md) shows runtime processor, memory, graphics, boot and storage information.

Start includes **Wyzar Quill** for Word (.docx) and Markdown documents
and **Wyzar Ledger** for Excel (.xlsx) and CSV spreadsheets. See [writing and spreadsheets](docs/OFFICE.md) for
shortcuts, formulas and file limits.

Normal boot automatically selects the validated S3 sleep backend on the
ThinkPad E470 firmware profile. Sleep preserves multicore operation, Intel
graphics/cursor/video, audio, PS/2 input and verified USB storage. A short
power-button press requests Sleep; the power button wakes the machine.
USB-keyboard wake is not yet configured. Unmatched machines retain their
existing S1 support or an unavailable Sleep action. See the
[sleep verification and integration record](docs/TESTING.md#e470-sleep-integration).

Keep the boot drive connected during sleep. If it is missing or changed on
wake, its existing filesystem handles stay offline and further sleep is
disabled. The desktop and power controls remain available; reconnect the
original drive and restart to restore system-disk access.

## CPU power management: support and verification TODO

> [!IMPORTANT]
> **CPU power-management coverage is incomplete. Expand support and verify each
> supported hardware family before claiming broad compatibility.**

The battery-boot performance correction currently accepts Intel family 6 models
`0x4E`, `0x5E`, `0x8E` and `0x9E`, with SpeedStep enabled and HWP disabled.
The correction is confirmed working on the reported Kaby Lake laptop
(`CPUID 0x806E9`); the other accepted models still need physical verification.
Other CPUs and existing HWP policies retain their firmware settings. This is a
startup correction, not full automatic CPU power management.

- [ ] Expand power-management support beyond the current Intel model list,
  including capability-based HWP support for newer Intel CPUs.
- [ ] Verify every currently accepted model on physical hardware: AC and battery
  cold boots/restarts, unplug/reconnect behaviour, idle and sustained workloads,
  responsiveness, thermals and battery consumption. Record results per system;
  QEMU tests do not establish hardware compatibility.
- [ ] Implement automatic performance scaling, AC/battery policies and user
  power profiles, with verification across supported systems.

See [power diagnostics, current limits and the hardware test procedure](docs/POWER_DIAGNOSTICS.md).

The [laptop battery tray](docs/BATTERY.md) uses standard ACPI battery/AC methods,
with charge/status, low-battery warnings and RAM diagnostics. Physical testing
starts with the E470, followed by Acer Nitro 5 AN517-54 and Dell; compatibility
with those laptops is still awaiting verification.

[Wallpaper settings and Screenshot](docs/DESKTOP_TOOLS.md) provide runtime
wallpaper preview/placement with persistence, and desktop/region PNG capture.
Image preparation and bounded PNG saving run outside the compositor.

## Build and run

The main OS includes the native WebKit browser. Automated first-time setup
supports **Ubuntu 22.04 x86-64**, including Ubuntu 22.04 in WSL:

```sh
cd ~
git clone --depth 1 --recurse-submodules https://github.com/SilentScream999/MyOS.git
cd MyOS
./setup.sh
make clean && make iso && make run
```

Setup installs missing Ubuntu development packages using sudo, initializes the
pinned Limine submodule, downloads and verifies the browser sources/compiler,
and builds the JavaScriptCore interpreter and WebCore worker. It generates an
ignored `config.local.mk` with optimized builds and QEMU networking enabled.
Allow an hour or more for the first engine build and several GiB of RAM. Use
`./setup.sh --jobs 2` to reduce compiler concurrency. Re-run setup after an
interruption; verified downloads and completed object files are reused.

Build caches live on the Linux filesystem under `~/.cache/wyzar/`
(or XDG_CACHE_HOME), separately for each checkout. Choose a different Linux
location with `./setup.sh --cache-dir /path/to/cache` on the first run.
Existing local configurations are retained. `make setup` also runs setup;
`make setup-check` checks host packages and configured caches without
installing, downloading or building. A fresh PC builds its own caches;
they are not copied from another machine.

After setup, use the normal build commands below. `make clean` retains the local
configuration, upstream SDK/JSC/WebCore caches and saved USB data. A clean
build recompiles project outputs and relinks the browser against those caches.
Other host distributions still require manual dependency setup; see
[Browser](docs/BROWSER.md) for manual builds, QEMU tests and port status.

`make run` builds the kernel, ISO and USB image, then boots the ISO with USB
storage attached. It selects local `OVMF.fd` or installed
`/usr/share/OVMF/OVMF_CODE.fd`; override with `OVMF=/path/to/firmware.fd`.

| Command | Result |
|---|---|
| `make iso` | Build ISO and refresh USB boot/system files; preserve user data |
| `make iso GPU=0` | Build and refresh the same image with CPU-only rendering |
| `make usb-image` | Build/refresh `wyzar-usb.img` for flashing |
| `make run-usb` | Build/refresh and boot that USB image directly in QEMU |
| `make clean && make run FRESH=1` | Clean build and reset the selected system image |
| `make clean && make run FRESH=1 DEBUG=1` | Reset to a fixed 256 MiB test root |

The standard USB boots quietly with pinned boot files and supports
[TPM-backed saved Wi-Fi networks](docs/WIFI.md). Without a usable profile
key, connections remain temporary. Updating boot files can require saving
networks again.

For the tested single-display RTX 5080 desktop, [stage the 570.144 firmware](docs/RTX_5080.md#firmware-preparation)
once, then run `make usb-image`. Standard USB builds include the verified files
when available and retain the quiet WyzarOS entry. No firmware download is
required to build for Intel. See [RTX 5080 support and limits](docs/RTX_5080.md#standard-usb-image)
before using the driver.

Close QEMU before updating its image. `make clean` preserves the USB image;
`FRESH=1` resets its saved files/settings. Flash the whole `.img` for a writable
USB installation. Reflashing a physical stick replaces its contents; rebuilding
the host image does not update that stick in place.

Normal fresh images occupy 513 MiB, including a 256 MiB FAT16 boot partition and a 256 MiB ext4 seed. On larger
sticks, first boot can prepare a larger root while retaining that seed.
See [storage](docs/PERSISTENT_STORAGE.md) and [copy/paste build configurations](BUILD_CONFIGS.txt).

### Build options

Repeat options on each separate `make` invocation. Clean when changing compiler
options; header dependencies are tracked automatically.

| Option | Default | Purpose |
|---|---|---|
| `OPT=-O2` | `-O0` | Kernel-wide optimization; test separately on hardware |
| `USER_OPT=-O0` | `-O2` | Userspace app optimization; use `-O0` for app debugging. Flag changes rebuild app objects automatically |
| `GPU=0` | `1` | Disable Intel GPU probing/acceleration; unsupported hardware falls back automatically |
| `GPU_COMPOSE=0` | `GPU` | Disable opaque GPU composition and rainbow |
| `GPU_PRESENT=0` | `GPU_COMPOSE` | Use CPU presentation instead of supported vblank page flips |
| `GPU_RENDER=1` | follows `GPU_COMPOSE` | Gen9 render-engine scaling after runtime discovery and pixel readback; `0` keeps blitter composition |
| `GPU_RCS_ALPHA=0` | follows `GPU_RENDER` | Use CPU SIMD for translucency while keeping validated Intel scaling and presentation |
| `GPU_WORKLOAD=1 GPU_FRAME_DIAGNOSTICS=1` | `0` | Enable GPU performance reports, workload counts and detailed frame timings |
| `DEBUG=1` | `0` | Fixed-size USB root policy; not a compiler debug switch |
| `BOOT_DIAGNOSTICS=1` | `0` | Visible boot stage and timer interrupt count on the splash, plus extra boot timings |
| `POWER_DIAGNOSTICS=1` | `0` | Verbose S3, EC/HKEY and audio-control logs plus diagnostic wake snapshots; normal builds retain errors and basic sleep/resume status |
| `SMP=0` | `1` | Disable AP startup and compositor pixel workers; omit the Limine MP request |
| `SMP_COMPOSITOR=0` | `1` | Keep the compositor task on the BSP while retaining AP startup and pixel workers |
| `SMP_GPU_WAIT_US=0` | `250` | Compositor AP timer-halt interval for GPU/display checks (1–1000 µs); 0 restores one-millisecond sleeps |
| `SMP_SELF_TEST=1` | `0` | Test AP compositor pixels, concurrent allocators and CPU-local entry; includes test-only NMI injections, used by `tests/qemu_smp_test.py` |
| `CLOCK_UTC_OFFSET_MIN=-420` | `0` | Minutes added to RTC for tray display |
| `CLOCK_SHOW_SECONDS=1` | `0` | Show seconds in the tray |
| `GB203=1` or `GB203=0` | `auto` with GPU enabled | Require or skip installing the staged RTX 5080 firmware on USB |
| `PERSIST_DISK=another.img` | `wyzar-usb.img` | Select the host system image |

## What works

- Native Doomgeneric port with software rendering, held keyboard and relative
  mouse capture, mixed PCM effects/General MIDI music and save/load support.
  A sampled GM bank is bundled, with an OPL fallback. Supply a compatible
  IWAD through the file picker or optional build flag. Host/QEMU checks cover
  the port; the owner confirms smooth fullscreen play and the effects dropout
  fix and sampled music on ThinkPad. Cached WAD reads and concurrent desktop
  loading are owner-confirmed on ThinkPad. Click during play to capture the
  pointer; Esc releases it. See [Doom](docs/DOOM.md).

- Native [Video Player](docs/VIDEO_PLAYER.md) for local H.264/AAC MP4 files,
  shared audio, filtered aspect-ratio display, sharp resizable controls, true
  fullscreen (F/F11, Escape to restore), pause, seeking, app volume/mute and replay.
  Software decoding supports 8-bit 4:2:0 video; begin with 480p/720p clips.

- MP3 file playback (`play /path/song.mp3`), shared mute/volume and multimedia-key
  controls, plus analog HDA diagnostics and short stereo test tones (`audio`,
  `audio test speaker`, `audio test headphone`); ThinkPad E470 headphones are
  confirmed working, and speakers are confirmed after `audio unmute`.
  E470 firmware-mute diagnostics/unmute and deferred PS/2 multimedia keys are
  implemented; E470 music and Fn media keys are confirmed working.
  Volume hold-repeat and a taskbar slider/mute popup share the retained popup
  renderer. Startup configures the captured E470 firmware's ACPI/software-key
  path automatically. Ordinary F1–F3 remain available to applications; volume
  follows the keyboard's FnLock mapping. USB HID media keys support boot keyboard
  usages and descriptor-based consumer reports, with independent hold-repeat for
  multiple keyboards and hub hotplug; Dareu EK815S media keys are confirmed working.
  The audio worker sleeps on events while idle, with timed service for active
  playback, held volume keys and explicitly armed diagnostics.
  See [audio](docs/AUDIO.md).
- Limine boot, ACPI power actions, physical/page/heap allocation and per-task
  kernel stacks/address spaces. Up to 32 logical CPUs can come online. After
  boot, the compositor task runs on a selected AP, preferring a separate
  physical core, while application code executes on the BSP. Shared kernel
  operations use a FIFO gate; kernel mapping changes use acknowledged TLB
  shootdowns. Other APs halt while idle. A single CPU keeps the compositor on
  the BSP; `SMP_COMPOSITOR=0` retains the earlier parallel-pixel-worker path.
  Task Manager shows every online logical processor, selectable history graphs
  and process CPU placement, with separate physical core/logical processor
  counts and SMT sibling groups; the desktop HUD shows CPU 0. See the
  [multicore plan](docs/MULTICORE_PLAN.md) for synchronization and validation.
- Native `.wiz` packages (icons/metadata inside, portable or installed) and `.elf` programs, spawn/wait/exit, foreground Ctrl+C and mapped
  user-window surfaces/events. Both extensions currently contain WyzarOS ELFs.
- Surface-backed desktop windows, damage tracking, taskbar, Start menu and
  CPU/SSE presentation fallback. Normal windows have cached shadows and opt-in
  client transparency; title-bar text, icons and controls are cached.
  Terminals use independent userspace console hosts.
  Open more from Start or with Ctrl+Alt+T. Shift+Up/Down scrolls terminal history.
  Taskbar buttons group windows by application. Select a group to pick a window,
  or use the overflow menu for applications beyond the available taskbar space.
- Start uses the taskbar's navy gradients and bordered controls, with an All apps
  header and Restart / Shut down buttons that flush storage before the power action.
- Native File Explorer: folder navigation, batch/recursive transfers, cross-volume
  moves, recoverable Trash, paged large-folder/search listings, rubber-band
  selection, cross-window file copy/cut/paste and drag-and-drop, cancellable
  selection beyond 512 items, persistent folder favourites, saved view/default-app
  preferences, sidebar drops, hover-open folders and a drag preview,
  sorting, recursive Properties, ZIP creation, text previews and double-click app
  launching. Ctrl+A selects all results; Ctrl+Shift+A selects the current page.
  See [Explorer](docs/EXPLORER.md) for workspace and ZIP limits. Open it from Start or `run /bin/explorer.wiz`.
- Native Notepad: text editing, 32-step grouped undo/redo, find/replace, logical line numbers, go-to-line,
  Save/Save As and unsaved-change prompts. Explorer
  opens text documents in it and offers a right-click Open with menu.
- Native File Search: cancellable recursive filename search, including hidden
  items, with result opening and containing-folder navigation.
- Native Archive Manager: browse stored/Deflate ZIP32/ZIP64 folders, inspect sizes/ratios/dates, test data and CRCs without extraction, open verified member copies and extract selected items or all contents into a
  new folder with progress/cancel, bounded output and CRC validation. Explorer
  opens ZIP contents in it, offers a separate compact extraction dialog, and
  creates ZIPs from selected files and folders, automatically using ZIP64 for
  large sizes/offsets. Both operations use bounded streaming buffers; the
  4,096-entry application limit and destination filesystem limits apply. See [search](docs/FILE_SEARCH.md) and
  [archives](docs/ARCHIVE_MANAGER.md).
- Native Image Viewer: PNG/JPEG, checkerboard transparency, fit/actual size,
  zoom and pan. Open from Start or double-click an image in Explorer.
- Native Music Player: MP3 streaming, play/pause/stop, elapsed time and app
  volume/mute. Shared OS mixing lets it play alongside Doom, with independent
  pause, volume and cleanup. Open from Start or double-click an MP3 in Explorer. See
  [Music Player](docs/MUSIC_PLAYER.md).
- Native Task Manager: selectable 60-second logical CPU graphs, physical-core
  and logical-processor counts, SMT sibling groups, collapsible Programs,
  Background processes and Kernel / System sections, CPU sorting within each,
  PID, CPU placement and scheduler state. Open with Ctrl+Shift+Esc, from Start, or
  `run /bin/task_manager.wiz`. The shortcut restores/focuses an existing window.
  Click Kernel details for an on-demand breakdown of input, USB, interrupts and
  scheduler CPU time; return to Processes to stop profiling.
- App manifests and runtime PNG icons with CPU alpha blending, theme fallback
  and demand-driven caching; PNG/JPEG wallpapers and runtime TTF fonts.
- Journaled ext4 root on USB, persistent apps/settings/files, atomic replacement,
  rename, directory operations and automatic first-boot capacity setup.
- External FAT32/exFAT drives in Explorer, progress/cancel for file transfers,
  local-clock timestamps and Eject with busy-drive checks.
- USB xHCI storage/HID/hubs, descriptor-based relative pointers, PS/2 keyboard
  and Synaptics input. Hardware coverage and limitations are in the input guide.
- Automatic Intel Gen9 probing, including visible opaque client composition
  and a resident rainbow palette. Chrome, image/font alpha and resize grips
  use CPU rendering. RCS scales clients and blends translucent windows by default
  after hardware readback checks, with CPU SIMD fallback. `GPU_RENDER=0` selects
  blitter composition.
  Client-only damage can combine BCS and
  RCS updates while retaining chrome, with CPU copies for uncovered wallpaper
  gaps and tiny resize grips. Supported hardware uses GPU copies to hidden scanout buffers
  and vblank page flips;
  unsupported firmware layouts keep CPU presentation. QEMU cannot
  validate Intel hardware or establish physical CPU savings.

The shell supports `help`, `ls`, `cd`, `pwd`, `mkdir`, `rmdir`, `df`, `write`,
`append`, `mv`, `cat`, `stat`, `rm`, `run`, `open bootlog`, `shutdown` and
`restart`. Paths can be relative. `run /bin/counter.elf` demonstrates a foreground
console app; `run /bin/win_test.elf` demonstrates mapped GUI surfaces.

## Documentation

| Guide | Purpose |
|---|---|
| [Project handoff](docs/AI_HANDOFF.md) | Current architecture, constraints, known gaps and verification boundary |
| [Possible next moves](docs/NEXT_STEPS.md) | Doom, MP4, Mesa and remaining platform/app/display options |
| [Storage](docs/PERSISTENT_STORAGE.md) | Boot layout, persistence, updates, recovery and diagnostics |
| [Networking](docs/NETWORKING.md) | Saved DHCP/static Network Settings, PCI/runtime diagnostics, MSI/PIC service and bounded reset/sleep reconnect; QEMU RTL8139, experimental E470 RTL8168GU, DNS and owned UDP/TCP sockets |
| [UTC and randomness](docs/SECURE_PLATFORM.md) | Saved RTC-to-UTC confirmation and bounded hardware random bytes used by the TLS client |
| [HTTPS Download](docs/HTTPS.md) | Native cancellable downloads with verified TLS 1.2/1.3, public CA trust and safe file publication |
| [Hardware targets](docs/HARDWARE_TARGETS.md) | E470-first validation fleet, device inventory and shared-driver plan |
| [ext4 internals](docs/EXT4.md) | Supported profile, capacity setup and write/recovery semantics |
| [Applications](docs/APP_LOADING.md) | `.wiz`/`.elf`, manifests, launch and process lifecycle |
| [App packages](docs/APP_PACKAGES.md) | Self-contained `.wiz` apps: icons, metadata, portable vs installed, `wiz` command |
| [File Explorer](docs/EXPLORER.md) | Native file browser, file operations, previews and app launching |
| [Notepad](docs/NOTEPAD.md) | Text editor, saving, shortcuts and Open with |
| [File Search](docs/FILE_SEARCH.md) | Recursive filename search, limits and result opening |
| [Archive Manager](docs/ARCHIVE_MANAGER.md) | ZIP browsing, extraction, limits and failure behavior |
| [Image Viewer](docs/IMAGE_VIEWER.md) | PNG/JPEG viewing, zoom, pan and memory limits |
| [Application memory](docs/APP_MEMORY.md) | Lazy allocation, per-app budgets, launch/close measurements and lifetime rules |
| [Common file dialogs](docs/FILE_DIALOGS.md) | Reusable Open/Save As browser for native apps |
| [Images/icons](docs/IMAGES.md) | Runtime resources, formats, themes, caching and memory lifetime |
| [Fonts](docs/FONTS.md) | Runtime TTF selection and limits |
| [USB/input](docs/USB_INPUT.md) | HID, hubs, reset/probe rules and hardware caveats |
| [Audio](docs/AUDIO.md) | HDA discovery, analog test tones and ThinkPad verification |
| [GPU/display roadmap](docs/GPU_DESKTOP_ROADMAP.md) | Current renderer and future display/GPU stages |
| [Syscalls](APIDocs/Syscalls.md) / [Window API](APIDocs/WindowAPI.md) | Native application interfaces |
| [Testing](docs/TESTING.md) | Host/QEMU commands and hardware verification scope |

Key gaps: ELF/user-pointer/window-ownership hardening, loader failure cleanup,
runtime timezone/DST, stable drive identity and recovery, internal-drive installation,
client present acknowledgments and hardware cursor support. Gen9 page flipping and RCS
scaling are enabled after runtime checks. Window surfaces default to opaque;
applications can opt into premultiplied source-over alpha.

## Source layout

`src/kernel.cpp` coordinates boot, presentation and input. `src/arch` contains
CPU/memory/platform code, `src/core` tasks/syscalls/TTY, `src/gui` rendering and
resources, `src/fs` VFS/RAMFS/ext4, and `src/drivers` device support. `user/`
contains the shell and example programs; `tools/` contains image/asset tooling.

Some generated outputs and large raw assets are already tracked. `.gitignore`
does not untrack them; keep generated artifacts separate from source reviews.

### Generated build files

Application executables are written to `build/*.elf`; packaged apps are in
`build/packages/`. For example, `make build/settings.elf` builds Settings.
Legacy commands such as `make settings.elf` still work as aliases and write
into `build/`. Guest paths such as `/bin/init.elf` stay the same.

Executables, object/dependency files, `initrd_root/`, `iso_root/`, and generated
boot images are ignored by Git. A fresh checkout needs a build before booting.

## Desktop usability and quick kernel iteration

- [Desktop shortcuts, virtual desktops and Quick Settings](docs/DESKTOP_USABILITY.md)
- [Incremental pinned boot-set updates without Rufus](docs/BOOT_UPDATE.md)
