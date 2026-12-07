Opal OPL3 emulator, C port maintained in libADLMIDI.
Source: https://github.com/Wohlstand/libADLMIDI/tree/117a2d7506ec379e0f26732f010082908bb83965/src/chips/opal
Pinned revision: 117a2d7506ec379e0f26732f010082908bb83965
Public domain per upstream LICENSE.txt. opal.h is unmodified.
Local change in opal.c: multiply signed vibrato by the octave scale rather
than left-shifting a potentially negative value (ASan/UBSan validation).
Doom uses melodic GENMIDI percussion, so hardware rhythm mode is unnecessary.
