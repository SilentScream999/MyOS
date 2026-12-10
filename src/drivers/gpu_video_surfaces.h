#pragma once
#include "gpu_avc_probe.h"

// One VCS writer, one retained prediction reference, up to nine player frames
// and four compositor jobs. Slot metadata is shared with the desktop task.
namespace video_pool {
constexpr unsigned count=16,stride=avc_probe::surface,bytes=count*stride;
constexpr uint32_t va=0x58000000;
static_assert(!(stride%4096)&&!(avc_probe::bytes%4096));
// GGTT addresses stay fixed, but physical frames are backed on first use.
// Boot verification needs only slots 15 and 1, not the entire 48 MiB pool.
static uint8_t* pixels[count];
static uint64_t physical[count];
static bool mapped[count];
static bool boot_pinned(unsigned index){return index==1||index==15;}
static bool ready;
struct Surface {
    uint64_t token;
    unsigned pid,w,h,readers;
    unsigned offset()const;
};
static Surface surfaces[count];
inline unsigned Surface::offset()const{return avc_probe::bytes+(this-surfaces)*stride;}
static Surface* find(unsigned pid,uint64_t token){
    if(token)for(auto& s:surfaces)if(s.token==token&&s.pid==pid)return &s;
    return nullptr;
}
static Surface* acquire(unsigned pid,uint64_t token,unsigned w,unsigned h){
    TtyIrqGuard guard;
    auto* s=find(pid,token);
    if(!s||s->w!=((w+15)&~15u)||s->h!=((h+15)&~15u))return nullptr;
    ++s->readers;
    return s;
}
static void drop(Surface*& s){
    TtyIrqGuard guard;
    if(s){--s->readers;s=nullptr;}
}
}
