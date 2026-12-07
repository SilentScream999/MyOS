#pragma once
#include "../../src/core/avc.h"
typedef struct WyzAvcState {
    uint8_t* pixels;
    uint64_t token;
    unsigned verified,used,coding,width,height;
    int failure;
    const void* reference;
    int64_t (*submit)(WyzAvc*);
} WyzAvcState;
