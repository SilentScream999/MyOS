#pragma once
#include <stdint.h>
// Opaque, tightly packed BGRA viewport. The caller owns the chrome and
// optional right-hand strip (for an overlaid scrollbar). No GPU addresses.
struct BgraPresent {
    uint64_t pixels;
    uint32_t width,height,top,canvasHeight,right,reserved;
    bool valid()const{
        return pixels && width && width<=1920 && height && height<=1080 &&
            canvasHeight<=1080 && height<=canvasHeight && top<=canvasHeight-height &&
            right<width && !reserved && width*height*4<=1920*1080*3/2;
    }
};
static_assert(sizeof(BgraPresent)==32);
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

struct VideoPresentSurface { VideoPresent frame; uint64_t token; };

// Premultiplied BGRA regions of the owned canvas inside the fitted picture.
// A zero token selects staged I420. The kernel snapshots all regions at submit.
struct VideoOverlayRect { uint32_t x,y,w,h; };
struct VideoPresentControls {
    VideoPresentSurface source;
    uint32_t count;
    VideoOverlayRect regions[3];
    static constexpr unsigned capacity=512*1024;
    bool valid()const{
        const auto& f=source.frame;
        if(!f.valid()||!count||count>3)return false;
        unsigned used=0;
        for(unsigned i=0;i<count;++i){
            auto r=regions[i];
            if(!r.w||!r.h||r.w>f.w||r.h>f.h||r.x<f.x||r.y<f.y||
               r.x>f.x+f.w-r.w||r.y>f.y+f.h-r.h)return false;
            used+=(r.w*r.h*4+63)&~63u;
        }
        return used<=capacity;
    }
};
