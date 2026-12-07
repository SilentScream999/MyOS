#pragma once
#include "../../src/core/avc.h"
typedef struct WyzSurface {
    uint64_t token;
    unsigned w,h;
} WyzSurface;
struct AVBufferRef;
struct AVBufferRef* wyz_surface_new(unsigned w,unsigned h);
int wyz_surface_read(WyzSurface*,uint8_t* planes[3],const int* stride,unsigned w,unsigned h);
typedef struct WyzAvcState {
    uint8_t* pixels;
    uint64_t token;
    unsigned verified,used,coding,width,height;
    int failure,direct;
    const void* reference;
    int64_t (*submit)(WyzAvc*);
} WyzAvcState;
