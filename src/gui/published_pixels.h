#ifndef WYZAR_PUBLISHED_PIXELS_H
#define WYZAR_PUBLISHED_PIXELS_H
#include <stdint.h>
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
