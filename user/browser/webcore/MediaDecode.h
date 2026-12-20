#pragma once
#include "../../video/media.h"

typedef struct BrowserAV BrowserAV;
typedef struct { unsigned width,height,rate,channels; int64_t duration; } BrowserAVInfo;
#ifdef __cplusplus
extern "C" {
#endif
BrowserAV* browser_av_open(const unsigned char*,unsigned,unsigned tracks,BrowserAVInfo*);
void browser_av_close(BrowserAV*);
int browser_av_step(BrowserAV*,MediaFrame*);
int browser_av_seek(BrowserAV*,int64_t);
#ifdef __cplusplus
}
#endif
