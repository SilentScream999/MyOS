#ifndef WYZAR_PARALLEL_ALPHA_H
#define WYZAR_PARALLEL_ALPHA_H
#include "alpha_renderer.h"

struct AlphaRenderJob {
    AlphaTarget target;
    AlphaSurface source;
    VisibleRect client,clip;
    uint64_t pixels=0;
};
static inline void alpha_render_job(void* context){
    auto& job=*(AlphaRenderJob*)context;
    job.pixels=alpha_render(job.target,job.source,job.client,job.clip);
    // Intel scanout RAM can be mapped write-combining. Drain this processor's
    // pixel stores before the mailbox publishes completion on ordinary RAM.
    __asm__ volatile("sfence":::"memory");
}
// Caller retains immutable source and exclusive target ownership through join.
// Both processors write disjoint row ranges. Small/aliased draws stay local.
template<class Start,class Join>
static uint64_t alpha_render_parallel(AlphaTarget target,AlphaSurface source,
        VisibleRect client,VisibleRect clip,Start start,Join join){
    auto r=visibility_intersect(client,visibility_intersect(clip,{0,0,target.width,target.height}));
    auto local=[&](){return alpha_render(target,source,client,clip);};
    if(!visibility_valid(r)||r.y2-r.y1<2||
       (int64_t)(r.x2-r.x1)*(r.y2-r.y1)<65536||
       source.height<=0||source.pitch<=0||target.height<=0||target.pitch<=0)return local();
    uint64_t src=(uintptr_t)source.pixels,dst=(uintptr_t)target.pixels;
    uint64_t src_size=(uint64_t)source.pitch*source.height,dst_size=(uint64_t)target.pitch*target.height;
    if(src>UINT64_MAX-src_size||dst>UINT64_MAX-dst_size||
       (src<dst+dst_size&&dst<src+src_size))return local();
    int middle=r.y1+(r.y2-r.y1)/2;
    AlphaRenderJob job{target,source,client,{r.x1,r.y1,r.x2,middle}};
    auto handle=start(alpha_render_job,&job);
    if(!handle)return local();
    uint64_t pixels=alpha_render(target,source,client,{r.x1,middle,r.x2,r.y2});
    join(handle);
    return pixels+job.pixels;
}
#endif
