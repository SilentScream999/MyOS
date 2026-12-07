/* Native Doom music backend. GPL-2.0-or-later. */
#ifndef WYZAR_DOOM_MUSIC_H
#define WYZAR_DOOM_MUSIC_H
void doom_music_sample(int rate, int *left, int *right);
int doom_music_active(void);
extern unsigned doom_music_notes, doom_music_peak;
int doom_sound_music_open(void);
void doom_sound_pump(void);
const char*doom_music_backend(void);
void doom_sound_report_backend(void);
#endif
