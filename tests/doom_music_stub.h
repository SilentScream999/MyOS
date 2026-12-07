/* Effects-only regressions isolate music with silence. */
unsigned doom_music_notes,doom_music_peak;
int doom_music_active(void){return 0;}
void doom_music_sample(int rate,int*l,int*r){(void)rate;*l=*r=0;}
const char*doom_music_backend(void){return "test silence";}
