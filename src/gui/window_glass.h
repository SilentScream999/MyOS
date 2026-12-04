#pragma once
#include <stdint.h>

// In-place blur of a clipped, opaque compositor destination. Pitch is in pixels.
struct GlassOverlay {
    const uint32_t* pixels;
    int width,height,pitch; // Source pitch in pixels.
    int display_width,display_height,offset_x,offset_y;
};
void window_glass_blur(uint32_t* pixels,int pitch,int width,int height,const GlassOverlay* overlay=nullptr);
