#ifndef WYZAR_GPU_UPLOAD_CACHE_H
#define WYZAR_GPU_UPLOAD_CACHE_H
#include <stdint.h>

// GPU staging contains one complete source. Revision zero denotes mutable
// backing and deliberately never reuses bytes, even at the same address.
struct GpuUploadBand {
    uint64_t previous=0,offset=0,length=0;
};
struct GpuUploadCache {
    const void* source=nullptr;
    uint64_t bytes=0,revision=0,epoch=0;
    bool matches(const void* next,uint64_t size,uint64_t publication,uint64_t retirement) const {
        return publication&&source==next&&bytes==size&&revision==publication&&epoch==retirement;
    }
    GpuUploadBand range(const void* next,uint64_t size,uint64_t publication,
                        uint64_t retirement,GpuUploadBand band) const {
        if(publication && matches(next,size,band.previous,retirement) &&
           band.offset<size && band.length && band.length<=size-band.offset)
            return band;
        return {0,0,size};
    }
    void record(const void* next,uint64_t size,uint64_t publication,uint64_t retirement) {
        source=next;bytes=size;revision=publication;epoch=retirement;
    }
};
#endif
