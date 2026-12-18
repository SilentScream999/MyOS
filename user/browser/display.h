#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef void (*BrowserInput)(unsigned,int,int,unsigned,unsigned,int);
void browser_display_init(int w,int h,BrowserInput send);
void browser_display_resize(int w,int h);
void browser_display_input(unsigned type,int x,int y,unsigned key,unsigned mods,int delta);
void browser_display_present(void);
void browser_display_close(void);
unsigned browser_display_frames(void);
#ifdef __cplusplus
}
#endif
