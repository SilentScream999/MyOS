#pragma once
#include <stdint.h>
typedef struct {uint32_t* pixels; unsigned width,height;} BrowserImage;
#ifdef __cplusplus
extern "C" {
#endif
int browser_scale(uint32_t* dst,int stride,int w,int h,const BrowserImage* source);
int browser_gzip(char* bytes,unsigned* length,unsigned capacity);
int browser_png(BrowserImage*,const void*,unsigned length);
int browser_jpeg(BrowserImage*,const void*,unsigned length);
int browser_webp(BrowserImage*,const void*,unsigned length);
void browser_drop_image(BrowserImage*);
#ifdef __cplusplus
}
#endif
