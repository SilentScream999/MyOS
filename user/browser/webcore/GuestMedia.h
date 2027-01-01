#pragma once
#include <stdint.h>
extern "C" void wyzarMediaTick();
extern "C" bool wyzarMediaNeedsTick();
extern "C" bool wyzarVisibleVideo();
// The page worker exchanges bounded PCM with its parent; it has no audio syscall.
extern "C" int64_t wyzarMediaAudio(uint32_t id,unsigned operation,const int16_t*,unsigned bytes);
