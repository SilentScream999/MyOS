#ifndef WYZAR_GPU_UPLOAD_STORAGE_H
#define WYZAR_GPU_UPLOAD_STORAGE_H
#include "gpu_upload_cache.h"

// Only staging copies use this reclaimable ownership. Context/ring/scanout
// storage keeps its pinned lifetime. IO must prove fence, context schedule-out
// and consumed ring HEAD before replacing or releasing an existing mapping.
struct GpuUploadStorage {
    uint8_t* pixels=nullptr;
    uint64_t physical=0,capacity=0;
    GpuUploadCache cache{};
    bool retired=false;
    void retire(const void* source){if(source&&cache.source==source)retired=true;}
    template<class IO> bool reserve(uint64_t bytes,IO& io){
        if(bytes<=capacity)return true;
        if(!io.idle())return false;
        uint64_t next=1024*1024;while(next<bytes)next*=2;
        uint64_t address=io.allocate(next/4096);if(!address)return false;
        auto* cpu=io.cpu(address);
        // A partially installed mapping is quarantined by the caller. Neither
        // the new pages nor the previous allocation may be freed on failure.
        if(!io.map(cpu,next))return false;
        if(physical)io.free(physical,capacity/4096);
        pixels=cpu;physical=address;capacity=next;return true;
    }
    template<class IO> bool collect(IO& io){
        if(!retired||!physical||!io.idle())return false;
        if(!io.unmap(capacity))return false;
        io.free(physical,capacity/4096);
        pixels=nullptr;physical=capacity=0;cache={};retired=false;return true;
    }
};
#endif
