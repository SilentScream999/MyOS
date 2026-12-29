#include "overlay_renderer.h"
#include "../core/string.h"

// Thin vertical outlines are usually just two pixels wide. Copy them as whole
// pixels rather than issuing eight separate byte stores to the framebuffer.
static inline void overlay_copy(uint32_t* destination,const uint32_t* source,int bytes) {
    auto* out=(volatile uint32_t*)destination;
    while(bytes&&((uintptr_t)out&15)){*out++=*source++;bytes-=4;}
    int bulk=bytes&~15;
    if(bulk){memcpy_vram_sse_headless((void*)out,source,bulk);out+=bulk/4;source+=bulk/4;bytes-=bulk;}
    while(bytes){*out++=*source++;bytes-=4;}
}

void overlay_render_span(const OverlayTarget& target,int left,int right,int y,const OverlayFrame& frame,const uint32_t* sprite) {
    if(left<0)left=0;if(right>target.width)right=target.width;
    if(left>=right||y<0||y>=target.height)return;
    if(target.damage)target.damage(left,right,y);
    auto* source=(const uint32_t*)(target.source+(uint64_t)y*target.pitch);
    auto* destination=(uint32_t*)(target.destination+(uint64_t)y*target.pitch);
    overlay_present_row(destination,source,left,right,y,frame,
        [sprite](const OverlayCursor&,int x,int cy){return sprite[(cy+CURSOR_SPRITE_ORIGIN)*CURSOR_SPRITE_SIZE+x+CURSOR_SPRITE_ORIGIN];},
        [](uint32_t* d,const uint32_t* s,int bytes){overlay_copy(d,s,bytes);});
}
void overlay_render_transition(const OverlayTarget& target,const OverlayFrame& previous,const OverlayFrame& next,
                               const uint32_t* sprite,bool scene_changed) {
    overlay_transition(previous,next,target.height,[&](int left,int right,int y){
        overlay_render_span(target,left,right,y,next,sprite);
    },scene_changed);
}
void overlay_render_ink(const OverlayTarget& target,const OverlayFrame& frame,const uint32_t* sprite){
    auto span=[&](int left,int right,int y,uint32_t color){
        if(y<0||y>=target.height)return;if(left<0)left=0;if(right>target.width)right=target.width;
        auto* row=(volatile uint32_t*)(target.destination+(uint64_t)y*target.pitch);
        for(int x=left;x<right;++x)row[x]=color;
    };
    const auto& s=frame.selection;
    for(int y=s.y;s.active()&&y<s.y+s.h;++y)
        selection_outline_spans(s,y,[&](int a,int b){span(a,b,y,0xffe7d9ff);});
    for(unsigned i=0;i<frame.count;++i){const auto& r=frame.outlines[i];
        for(int y=r.y;y<r.y+r.h;++y)overlay_outline_spans(r,y,[&](int a,int b){span(a,b,y,0xffffffff);});
    }
    if(frame.badge.count)for(int y=0;y<DRAG_BADGE_HEIGHT;++y)for(int x=0;x<DRAG_BADGE_WIDTH;++x){
        auto color=drag_badge_pixel(frame.badge,frame.badge.x+x,frame.badge.y+y);
        if(color)span(frame.badge.x+x,frame.badge.x+x+1,frame.badge.y+y,color);
    }
    for(int y=0;y<CURSOR_SPRITE_SIZE;++y)for(int x=0;x<CURSOR_SPRITE_SIZE;++x){
        auto color=sprite[y*CURSOR_SPRITE_SIZE+x];if(!color)continue;
        int dx=frame.cursor.x+x-CURSOR_SPRITE_ORIGIN,dy=frame.cursor.y+y-CURSOR_SPRITE_ORIGIN;
        span(dx,dx+1,dy,color);
    }
}
