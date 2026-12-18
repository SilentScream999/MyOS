#pragma once
#include <stdint.h>
int graphics_clear(uint32_t* pixels,int w,int h,uint32_t color);
int graphics_clip_test(void);
void graphics_copy(uint32_t* dest,const uint32_t* src,int w,int h);
