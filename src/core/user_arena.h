#pragma once
#include <stdint.h>

// An explicit, process-owned arena, separate from ELF, stack and borrowed
// window mappings. No page faults or allocator work in the compositor.
constexpr uint64_t USER_ARENA_BASE=0x4000000000ULL;
constexpr uint64_t USER_ARENA_BYTES=192ULL*1024*1024;
template<class IO>
static uint64_t user_arena_allocate(uint64_t& used,uint64_t bytes,IO& io,uint64_t limit=USER_ARENA_BYTES){
    constexpr uint64_t page=4096;
    if(!bytes||bytes>64ULL*1024*1024||used>limit||used%page)return 0;
    bytes=(bytes+page-1)&~(page-1);
    if(bytes>limit-used)return 0;
    uint64_t start=USER_ARENA_BASE+used;
    // Never overwrite an ELF or any other pre-existing user mapping.
    for(uint64_t at=start;at<start+bytes;at+=page){
        if(io.mapped(at))return 0;
        if((at-start)%65536==61440)io.checkpoint();
    }
    used+=bytes;
    for(uint64_t at=start;at<start+bytes;at+=page){
        io.install(at);
        if((at-start)%65536==61440)io.checkpoint();
    }
    return start;
}
