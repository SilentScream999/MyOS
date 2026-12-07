Doom for WyzarOS (Doomgeneric engine)

This engine and its native adapter are GPL-2.0-or-later. See COPYING.
Corresponding source and build instructions are in the accompanying WyzarOS
source tree: third_party/doomgeneric/, user/doom/, and docs/DOOM.md.
Upstream: https://github.com/ozkl/doomgeneric
Pinned revision: e257a09527062bfb986b6e5e0780839b6cbd5b71

Game data is separate and has its own license. Supply a compatible IWAD using
the file picker, or place doom1.wad, doom.wad, doom2.wad, freedoom1.wad or
freedoom2.wad in /home/doom/. No commercial WAD is included in this package.

Arrow keys move/turn; WASD moves/strafes; Ctrl fires; Space/E uses doors;
Shift runs; 1-7 selects weapons; Esc opens the menu; Enter confirms;
F2 saves; F3 loads. Click during a level to capture the mouse for turning/firing.
Esc releases the mouse and opens the menu. Focus loss also releases capture.
Sound effects and MUS/MIDI music play together. Installed builds use sampled
General MIDI through TinySoundFont and /share/doom/TimGM6mb.sf2 (GPL-2.0).
When that shared bank is unavailable, music uses your WAD's GENMIDI instruments
through Opal OPL3. The game's Sound Volume menu controls effects/music separately.
Opal OPL3 source: third_party/opal/ (see OPAL-LICENSE.txt).
TinySoundFont source: third_party/tinysoundfont/ (TINYSOUNDFONT-LICENSE.txt).
Sound bank source/license: third_party/timgm6mb/ and /share/doom/TimGM6mb-*.txt.
