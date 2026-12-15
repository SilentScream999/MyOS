#ifndef WYZAR_BOOT_SPLASH_TIMING_H
#define WYZAR_BOOT_SPLASH_TIMING_H
#include <stdint.h>

// Called only while the splash owner excludes local interrupt reentry.
static inline bool boot_splash_advance(uint64_t now,uint64_t& last,uint64_t frame_ticks,uint32_t& phase){
    if(now<last){last=now;return false;}
    if(!frame_ticks||now-last<frame_ticks)return false;
    uint64_t frames=(now-last)/frame_ticks;
    last+=frames*frame_ticks; // Keep fractional time instead of drifting with call rate.
    phase=(phase+(uint32_t)(frames&255)*6)&255;
    return true;
}
#endif
