#pragma once
#include <stdint.h>
// Tightly packed 8-bit I420. All coordinates are local to the owned canvas.
struct VideoPresent {
    uint64_t pixels;
    uint32_t width,height,matrix,x,y,w,h,canvas_w,canvas_h;
    bool valid()const{
        return width&&height&&width<=1920&&height<=1080&&!((width|height)&1)&&
            matrix>=1&&matrix<=4&&canvas_w&&canvas_h&&canvas_w<=1920&&canvas_h<=1080&&
            w&&h&&w<=canvas_w&&h<=canvas_h&&x<=canvas_w-w&&y<=canvas_h-h;
    }
};
