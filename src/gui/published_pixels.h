#ifndef WYZAR_PUBLISHED_PIXELS_H
#define WYZAR_PUBLISHED_PIXELS_H
#include <stdint.h>
struct PublishedPixels {
    void* allocation;
    uint32_t* pixels;
    uint64_t capacity,retired_frame;
    int width,height;
    uint64_t revision;
};
// Readers serialize capture with publication. SYS_WIN_PUBLISH stamps the
// retired slot with the current compositor frame and cannot reuse it until
// the next frame, so this copied descriptor remains valid for the whole frame.
struct PublishedFrame {
    uint64_t frame=0;
    PublishedPixels captured{};
    const PublishedPixels& sample(uint64_t current,const PublishedPixels& latest){
        if(frame!=current){captured=latest;frame=current;}
        return captured;
    }
};
#endif
