#ifndef DOOM_GM_H
#define DOOM_GM_H
#ifdef DOOM_MUSIC_OPL_ONLY
static int doom_gm_init(void){return 0;}
static void doom_gm_reset(int rate){(void)rate;}
static void doom_gm_event(unsigned type,unsigned ch,unsigned a,unsigned b){(void)type;(void)ch;(void)a;(void)b;}
static void doom_gm_render(short*p,unsigned n){(void)p;(void)n;}
static void doom_gm_close(void){}
#else
int doom_gm_init(void);
void doom_gm_reset(int rate);
void doom_gm_event(unsigned type,unsigned ch,unsigned a,unsigned b);
void doom_gm_render(short*p,unsigned n);
void doom_gm_close(void);
#endif
#endif
