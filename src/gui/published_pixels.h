#ifndef WYZAR_PUBLISHED_PIXELS_H
#define WYZAR_PUBLISHED_PIXELS_H
#include <stdint.h>
#include "src/drivers/gpu_upload_cache.h"
struct PublishedPixels {
    // CPU snapshots own page-aligned physical spans (capacity is page-rounded).
    // Return them only after the existing compositor-frame retirement check.
    void* allocation;
    uint32_t* pixels;
    uint64_t capacity,retired_frame;
    int width,height;
    uint64_t revision;
    // Borrowed from the render engine. CPU publications keep their own
    // allocation, and only the frame-local descriptor aliases this target.
    uint32_t* video=nullptr;
    // The alternate snapshot is one publication behind. Catch up on the
    // previous damage too, but only when its exact revision is known.
    GpuUploadBand uploadBand{};
    uint64_t baseRevision=0;
    uint32_t damageTop=0,damageEnd=0;
    void copyRange(const PublishedPixels& target,int w,int h,uint32_t& first,uint32_t& end) const {
        if(!baseRevision||baseRevision!=target.revision||video||target.video||
           width!=w||height!=h||target.width!=w||target.height!=h||
           damageEnd<=damageTop||damageEnd>uint32_t(h)){
            first=0;end=h;
            return;
        }
        if(first>damageTop)first=damageTop;
        if(end<damageEnd)end=damageEnd;
    }
};
// Readers serialize capture with publication. SYS_WIN_PUBLISH stamps the
// retired slot with the current compositor frame and cannot reuse it until
// the next frame, so this copied descriptor remains valid for the whole frame.
struct PublishedFrame {
    uint64_t frame=0;
    PublishedPixels captured{};
    const PublishedPixels& sample(uint64_t current,const PublishedPixels& latest){
        if(frame!=current){
            captured=latest;
            if(captured.video)captured.pixels=captured.video;
            frame=current;
        }
        return captured;
    }
};
#endif
