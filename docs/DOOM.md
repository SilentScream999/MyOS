# Doom

The native Doomgeneric port is `/bin/doom.wiz`. Launch it from Start or run
`run /bin/doom.wiz`. It requires WyzarOS ABI 21 and a separate compatible IWAD.
The engine uses software rendering into a 640×400 native window; desktop resizing
and maximizing scale that canvas through the existing compositor.

## Game data

The normal build bundles the engine only. At launch it checks `/home/doom/`,
`/home/` and `/share/doom/` for `doom.wad`, `doom1.wad`, `doom2.wad`,
`freedoom1.wad` or `freedoom2.wad`, matching case-insensitively while opening
the exact directory spelling. Thus `/home/doom/Doom.WAD` wins over bundled
Freedoom on ext4. Each directory is searched in that order, with original
Doom names preferred to Freedoom within it. Invalid IWADs are skipped.
Otherwise a file picker opens. Explorer's
Open with can pass an IWAD as the launch document. PWAD mods alone cannot start
the game. Use trusted, vanilla-compatible IWADs; basic header/directory bounds
checks are not a general hostile-WAD sandbox.

You can optionally include a locally supplied IWAD when building:

```sh
make iso DOOM_WAD=/path/to/freedoom1.wad DOOM_WAD_LICENSE=/path/to/COPYING
```

Keep its recognized filename. Repeat these options on subsequent image builds;
omitting them produces an engine-only image. `/share/doom/` is managed system
content. Put personal WADs in `/home/doom/` to retain them across system refreshes.
The installer copies selected game data and its license into both the recovery
filesystem and the persistent ext4 root. Refreshes retain previously installed
optional data when no replacement is selected.
No commercial Doom game data is checked into this repository. Freedoom's
[official release](https://github.com/freedoom/freedoom/releases/tag/v0.13.0)
provides free replacement game data under its own license. Its larger levels
can exceed this engine's vanilla limits; the first level is the initial smoke
test, not certification of every map.

## Controls and saves

Click the Doom window to focus it. Arrow keys move/turn; W/S move, A/D strafe,
Ctrl fires, Space or E uses doors, Shift runs and 1–7 select weapons. Esc opens
the menu, Enter confirms, Tab opens the map, F2 saves and F3 loads. WASD/E aliases
apply during play; menus retain ordinary letters for save descriptions.

Click the game during a level to capture the mouse. Gameplay retains the original
image without a capture-instruction bar over the HUD. Horizontal relative motion
turns without a desktop edge limit; the left button fires. Esc releases capture
and opens the menu. Click again during play to recapture. Focus loss, minimized
or closed windows and desktop popups also release capture. The desktop pointer
is hidden and stays at its previous position while captured. Keyboard turning
remains available. A still-held key can resume when focus returns. Minimized
games continue simulating.

Saves are stored in `/home/doom/saves/<IWAD filename>/`. The staged save is
flushed and closed before safe publication through FILE_OPERATION. An I/O
failure retains the previous save and reports an error. In RAM recovery mode,
saves last only until reboot. Configuration persistence is disabled in upstream
Doomgeneric; menu options currently apply to the running session.

DMX sound effects and MUS/MIDI music are mixed in software into 48 kHz stereo PCM.
The owner confirmed that servicing audio during WAD reads fixed effects
dropouts on the ThinkPad. The owner then reported E1M1 music sounded twangy/off
compared with the linked YouTube rendition. Sampled General MIDI is now the
default when the bundled `/share/doom/TimGM6mb.sf2` is available. It uses
TinySoundFont and a complete licensed GM instrument/drum bank; no other audio
app is required. This is a sampled GM rendition, not a claim to duplicate the
recording's exact sound bank or effects. The owner confirmed that it sounds
right, with slightly different instruments.
If the bundled bank is absent or cannot load, music falls back to Opal OPL3
with the IWAD's GENMIDI instruments. That fallback now uses DMX-compatible
frequency and volume tables, note-offset wrapping, and note 60 for non-fixed
percussion, replacing the initial approximate MIDI-Hz/volume conversion.
Title, level, intermission and ending tracks follow the game's normal music
selection. MUS and standard MIDI format 0/1 tracks support tempo changes,
programs, percussion, volume/expression, sustain, pitch bend, pan and looping.
The game's Sound Volume menu adjusts effects and music separately; pause/resume
also pauses/resumes music. MIDI SysEx and aftertouch are ignored; compressed
replacement music and external soundfonts are not supported.
The PCM target stays about 85 ms when synthesis is fast. If music synthesis is
slow, it grows to eight times the longest measured 1024-frame synthesis batch,
with a 350 ms cap. This covers uneven synthesis/frame costs in CPU emulators
while retaining the short queue on faster hardware. It cannot compensate for
synthesis that is consistently slower than realtime.
The stream is
shared: Doom and Music Player can now play simultaneously. The OS owns mixing,
with per-PID queues, gain/mute, pause, played counters and independent cleanup.
Startup retries temporary audio-worker contention with a bounded delay. PCM DMA
remains stopped until the first actual effect or music track has been loaded, rather than
starting a silence queue while the engine loads resources. After a stream
failure, later effects or active music can reopen it with at most three attempts spaced at least
one second apart; stale queued effects are dropped.
File I/O services input/audio between bounded 4 KiB cache reads and buffered
save writes, so long sequences of USB I/O do not wait for a game frame to refill
PCM. This cannot prevent starvation inside one long blocking kernel operation.
The status file records the longest audio-service gap to distinguish those
stalls from shorter intervals. If sound cannot open or later stops, a banner explains the state and
`/home/doom/audio-status.txt` records the stage, result, PCM rate, effect count,
mixed peak, recovery count, last failure, service gap and master mixer state.
It also identifies the selected music backend and the longest mixing batch.
Diagnostics are written before DMA starts or
after it stops, so a filesystem flush cannot starve live playback. Output errors
close the stream and let gameplay continue. Networking,
multiplayer, arbitrary mods and full limit-removing compatibility are follow-ups.
Closing the window releases the PCM stream, window surfaces and process arena.

## Loading and other app launches

The native WAD reader caches four 64 KiB blocks with LRU replacement, keeping
nearby directory, texture and lump reads off USB after the first fill. This is
a bounded 256 KiB cache per open WAD, not a whole-WAD RAM copy or an enlarged
24 MiB arena. Every fill services input/audio before and after bounded reads.
The libc seek path also retains a valid read buffer for seeks inside that buffer.

The desktop has three launch workers sharing a guarded FIFO request queue.
Only idle workers are woken for new requests; an active worker's storage sleep
is preserved. Executables are read in 64 KiB chunks, releasing the filesystem
lock and yielding between chunks. Private address-space construction yields
every 64 pages. Fresh physical pages are already zeroed by the allocator, so
the loader no longer clears BSS/stack pages a second time. A changing executable
revision aborts a chunked load. Filesystem locking and task stack guards remain.

Recorded cold QEMU USB startup with the same Freedoom/GM setup: 8107.73 ms
before versus 553.41 ms after (engine initialization/first paint: 8072.13 ms
versus 476.59 ms). These are emulator measurements, not ThinkPad timings.
A counted host regression reduces 1000 nearby small lump reads to one disk
read and validates eviction, bounds, partial/errors and independent WADs.
With a private Doom ELF padded to 31 MiB and USB throttled to 2 MiB/s, actual
Start/shortcut launches paint Task Manager at 565.38 ms and Terminal at
1558.45 ms while Doom's ELF is still loading (ready at 15380.01 ms). Normal
gameplay, held controls, sampled music/effects, save/load and close/relaunch pass.

## Source and verification

The pinned engine revision, copyright notices and GPL license are in
`third_party/doomgeneric/`. The WyzarOS adapter/runtime is `user/doom/` and uses
GPL-2.0-or-later. The image includes `/share/doomgeneric-license.txt`.
The pinned Opal OPL3 emulator is in `third_party/opal/`,
public domain according to its upstream license notice. That notice ships in the Doom package and at
`/share/opal-license.txt`. Rebuildable source and objects are available
through the accompanying source tree and `make doom.elf`.
TinySoundFont is pinned under `third_party/tinysoundfont/` (MIT); TimGM6mb 1.3
is under `third_party/timgm6mb/` (GPL-2.0-only, editable SF2 plus provenance,
copyright notice and full license). The bank and notices ship in `/share/doom/`;
the TinySoundFont license ships at `/share/tinysoundfont-license.txt` and in
the portable package. A package copied without the shared bank uses OPL.
`user/doom/dmx_tables.h` preserves Chocolate Doom's attributed GPL frequency
and volume tables with a pinned source revision. The GM adapter's bounded math
helpers are checked against host libm. A 64 KiB read cache loads the bank, and
the bank/voices fit the existing 24 MiB process arena; it has not been enlarged.

Local engine changes: remove the unused SDL sound-header dependency; terminate
after I_Quit; drain key releases in the same tick; display native fatal errors;
honor the save directory; check save flush/close errors and safely publish staged
saves. Other platform backends are not built. The private C runtime has a reusable
24 MiB heap limit and bounded file caches. ABI 25 commits that heap on demand
in 64 KiB growth units instead of backing 24 MiB in launch BSS. Blocks remain
reusable until process exit, with the engine/audio budgets preserved. See
[Application memory](APP_MEMORY.md).

```sh
make test-doom
python3 tests/qemu_doom_test.py /path/to/freedoom1.wad
```

Host tests cover allocator overflow/reuse/coalescing, resource-name formatting,
buffered reads/writes, seeking/EOF, PS/2 make/break and USB key state/removal.
Sound tests cover DMX sample bounds, mixed PCM, bounded queues, transient audio
worker contention and unavailable output. Pending PCM survives a busy response.
The QEMU test builds a private diskless ISO and checks live engine state rather
than accepting a running VM as proof of gameplay. Physical laptop input, sound,
resizing, performance and sustained stability still require hardware testing.

Recorded 2026-12-06 with Freedoom 0.13.0 Phase 1: all three ASan/UBSan host
suites pass. QEMU passes level startup, held controls/releases, focus loss,
keyboard/mouse turning, save/load position restoration, non-silent recorded PCM
and close/relaunch cleanup. Package verification passes. The trial ISO and host
USB image include the IWAD and its license; no physical drive was written.

Owner ThinkPad report, 2026-12-06: fullscreen Doom is smooth, with approximately
19% GPU use reported by the owner. Music files play on the same system, but Doom
has no audible output. This is not a controlled performance measurement or a
passed hardware audio check. Startup contention retries and visible/file error
reporting were added for the next hardware run; the physical cause is not yet
established. Check gunfire/menu effects separately from the unimplemented music.

The owner's supplied audio status then recorded `write failed`, result `-1`,
48000 Hz, zero effects/peak, volume 70 and mute off. Opening succeeded; the
failure occurred before any effect was mixed. This supports investigating early
DMA starvation during startup I/O, but does not distinguish underrun from the
other generic write errors without the corresponding Boot Log. The next change
defers DMA until a real effect and adds bounded stream recovery. Host tests cover
long idle startup without submissions, transient contention, failed writes and
successful demand-driven reopen. ThinkPad revalidation remains pending.

After the Replace crash fix, the owner successfully copied a new log: 119
effects, peak 11171, two recoveries, 48000 Hz, volume 70 and mute off. Audio
continuity remains unresolved. The following revision services audio between
buffered file operations. A timed host regression reproduces an underrun over
a 320 ms read sequence with servicing disabled, and keeps PCM running with the
same read timings when servicing is enabled. Normal QEMU gameplay, save/load,
recorded sound and close/relaunch also pass. These tests support the I/O fix;
they do not establish continuous audio on the ThinkPad.

The owner subsequently confirmed that the I/O servicing revision worked on
the ThinkPad, then requested the remaining audio. The new music backend uses
the IWAD's GENMIDI data and pinned Opal OPL3, mixed into the same effects PCM
stream. Music tests render all 41 songs
from Freedoom Phase 1 and cover format 0/1 MIDI, MUS, tempo changes, running
status, stereo pan, looping, pause/resume, volume, silent scores and malformed
input. Long score parsing also services audio between bounded event batches.
An additional timed PCM regression compares the fixed queue with the adaptive
music budget across a 160 ms frame stall.
All six ASan/UBSan suites pass. The full QEMU run with the Opal backend passes
title/level track playback, simultaneous effects, held controls/focus, save/load,
non-silent WAV output and close/relaunch. It records zero stream recoveries and
no underrun, DMA-stall or missed-service diagnostics. The new music still needs
its ThinkPad hardware retest; the earlier effects continuity fix is owner-confirmed.

For the E1M1 fidelity revision, all seven host sanitizer suites pass, including
the new sampled-GM integration and DMX pitch/volume regressions. Full QEMU
gameplay loads the bundled GM bank, synthesizes title/level music alongside
effects, saves/loads and closes/relaunches with no underrun diagnostics.
This is validated with Freedoom plus controlled guitar/drum notes, not the
owner's original Doom WAD or a waveform comparison with the YouTube upload.
