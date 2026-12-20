#pragma once
#include "gpu_video_surfaces.h"
#include "../core/video_present.h"

// Only the desktop task submits RCS work. Jobs own a staged copy or pin
// a kernel decode surface. No user mapping enters PPGTT.
namespace gpu_video {
// Current frame, retiring frame, next draw and producer. No target is
// writable again until the compositor has retired its last reader.
constexpr unsigned slots=4;
constexpr uint32_t base=0x50000000,step=0x400000,target=base+slots*step,target_step=0x800000;
constexpr unsigned input_bytes=1920*1080*3/2,output_bytes=1920*1080*4;
constexpr unsigned staging_bytes=input_bytes+VideoPresentControls::capacity;
struct Job {
    unsigned layers;
    VideoOverlayRect regions[3];
    VideoPresent frame;
    video_pool::Surface* surface;
    uint8_t* input;
    uint8_t* output;
    uint64_t input_physical,output_physical;
    bool mapped;
    uint64_t revision;
    unsigned pid;
    int id;
    enum State {Free,Filling,Ready,Drawing,Published} state;
};
static Job jobs[slots];
static bool cleanup_pending;
static bool sleeping;
static_assert(staging_bytes<=step&&output_bytes<=target_step);
static uint32_t mapped_source(const void* pixels,uint64_t revision){
    if(revision)for(unsigned i=0;i<slots;++i){
        auto& j=jobs[i];
        if(j.state==Job::Published&&j.output==pixels&&j.revision==revision)
            return target+i*target_step;
    }
    return 0;
}
static bool ready;
static uint32_t pitch(unsigned width){return (width+127)&~127u;}
static void copy(void* dst,const void* src,uint64_t bytes){
    asm volatile("rep movsb":"+D"(dst),"+S"(src),"+c"(bytes)::"memory");
}
static bool draw(Job& j){
    auto& f=j.frame;
    unsigned row=pitch(f.width),index=&j-jobs;
    GpuRenderRect rect{(int)f.x,(int)f.y,(int)(f.x+f.w),(int)(f.y+f.h)};
    GpuTextureDraw d{{base+index*step,f.width,f.height,row},
                     {target+index*target_step,f.canvas_w,f.canvas_h,f.canvas_w*4},rect,rect};
    if(!f.matrix){
        // Native-size BGRA texture. Clip away the browser-owned strip
        // without stretching the remaining pixels into a narrower rect.
        d.source.pitch=f.width*4;
        d.client.x2=f.width;
    }
    d.linear=f.matrix!=0;d.sample={0,0,(int)f.width,(int)f.height};d.video_matrix=f.matrix;
    if(j.surface){
        unsigned index=j.surface-video_pool::surfaces;
        d.source.address=video_pool::va+index*video_pool::stride;
        if(!video_pool::mapped[index]){
            if(!video_pool::pixels[index]||
               !render_map(d.source.address,video_pool::pixels[index],video_pool::stride))return false;
            video_pool::mapped[index]=true;
        }
        d.tiled_nv12=d.gpu_written=true;
    }
    if(!render_texture(d))return false;
    // Blend only the snapshotted UI patches, after conversion and before
    // publishing the target. The video surface never enters the CPU path.
    unsigned offset=input_bytes;
    for(unsigned i=0;i<j.layers;++i){
        auto r=j.regions[i];
        GpuRenderRect bounds{(int)r.x,(int)r.y,(int)(r.x+r.w),(int)(r.y+r.h)};
        GpuTextureDraw ui{{base+index*step+offset,r.w,r.h,r.w*4},d.destination,bounds,bounds,true};
        if(!render_texture(ui))return false;
        offset+=(r.w*r.h*4+63)&~63u;
    }
    vcs_runtime::invalidate(j.output,f.canvas_w*f.canvas_h*4);
    return true;
}
// Exercise both chroma channels and a scaled luma edge. A wrong format,
// binding or color matrix disables this optional path.
static bool probe(){
    if(g_igpu.devid!=0x5916)return true;
    // Reserve tables now. Runtime mapping only fills existing PTEs, with no
    // page allocation or large buffer clearing in the compositor.
    for(unsigned i=0;i<slots;++i)
        if(!render_reserve(base+i*step,staging_bytes)||
           !render_reserve(target+i*target_step,output_bytes))return true;
    if(!render_reserve(video_pool::va,video_pool::bytes))return true;
    auto& first=jobs[0];
    first.input=gpu_alloc_aligned(staging_bytes);
    first.output=gpu_alloc_aligned(output_bytes);
    if(!first.input||!first.output||!render_map(base,first.input,staging_bytes)||
       !render_map(target,first.output,output_bytes))return true;
    first.mapped=true;
    vcs_runtime::invalidate(first.output,output_bytes);
    Job& j=jobs[0];auto* output=j.output;
    for(unsigned pass=0;pass<2;++pass){
      if(pass){
        if(!video_pool::pixels[1]||!video_pool::pixels[15])return true;
        // VCS left its final 1080p prediction in slot 1. Check the shared
        // mapping and coded-height UV offset before the color pattern.
        j.frame={0,1920,1080,4,0,0,32,16,32,16};
        j.surface=&video_pool::surfaces[1];
        bool sampled=draw(j);j.surface=nullptr;
        if(!sampled)return false;
        for(unsigned i=0;i<32*16;++i)for(unsigned c=0;c<3;++c)
            if(output[4*i+c]<127||output[4*i+c]>131){
                gpu_log_hex("GPU: VCS to RCS probe mismatch",i);return true;
            }
        auto* p=video_pool::pixels[15];
        for(unsigned y=0;y<8;++y)for(unsigned x=0;x<16;++x)
            p[y*16+x]=x<8?80:160;
        for(unsigned i=0;i<64;++i)p[4096+i]=(i&1)?104:152;
        vcs_runtime::invalidate(p,8192);
      }
      for(unsigned m=1;m<=4;++m){
        j.frame={0,16,8,m,0,0,32,16,32,16};
        for(unsigned y=0;y<8;++y)for(unsigned x=0;x<16;++x)
            j.input[y*128+x]=x<8?80:160;
        memset(j.input+1024,152,256);memset(j.input+1280,104,256);
        vcs_runtime::invalidate(j.input,1536);
        if(pass)j.surface=&video_pool::surfaces[15];
        bool ok=draw(j);j.surface=nullptr;
        if(!ok)return false;
        bool hd=!(m&1),full=m>2;
        for(unsigned i=0;i<32*16;++i){
            unsigned x=i%32;
            int y=x<15?80:x==15?100:x==16?140:160;
            int l=(y-(full?0:16))*(full?256:298);
            int r=l-24*(hd?(full?403:459):(full?359:409));
            int g=l+24*((hd?(full?120:136):(full?183:208))-(hd?(full?48:55):(full?88:100)));
            int b=l+24*(hd?(full?475:541):(full?454:516));
            auto near=[](int a,int v){int delta=a-((v+128)>>8);return delta>=-2&&delta<=2;};
            auto* p=output+i*4;
            if(!near(p[0],b)||!near(p[1],g)||!near(p[2],r)||p[3]!=255){
                gpu_log_hex("GPU: video probe matrix",m);gpu_log_hex("GPU: video probe pixel",i);
                gpu_log_hex("GPU: video probe BGRA",((uint32_t*)output)[i]);
                return true;
            }
        }
      }
      if(!pass){
          ready=true;
          print((char*)"GPU: Gen9 I420 conversion and bilinear scaling PASSED");
      }else{
          video_pool::ready=true;
          print((char*)"GPU: Gen9 tiled NV12 direct sampling PASSED");
      }
    }
    return true;
}
static bool available(){return ready&&g_render_ready&&g_gpu_ready&&!g_gpu_quarantine_sources&&g_gpu_render_hook;}
static bool producers_idle(){
    for(auto& j:jobs)if(j.state==Job::Filling||j.state==Job::Drawing)return false;
    return true;
}
// Keep Ready/Published jobs and reader pins intact. Rebind the same backing;
// never replay the destructive boot color/decode probes over live frames.
static bool restore_mappings(){
    for(unsigned i=0;i<slots;++i){
        auto& j=jobs[i];
        if(!j.mapped)continue;
        if(!j.input||!j.output||!render_map(base+i*step,j.input,staging_bytes)||
           !render_map(target+i*target_step,j.output,output_bytes))return false;
    }
    for(unsigned i=0;i<video_pool::count;++i){
        if(!video_pool::mapped[i])continue;
        if(!video_pool::pixels[i]||!render_map(video_pool::va+i*video_pool::stride,
                                             video_pool::pixels[i],video_pool::stride))return false;
    }
    return true;
}
static void release(Job& j){TtyIrqGuard guard;j.state=Job::Free;}
static int64_t publish(int id,uint64_t addr,uint64_t size){
    while(__atomic_load_n(&sleeping,__ATOMIC_ACQUIRE))sleep_ms(1);
    if(!available()||!g_current_task)return -1;
    Window* win=wm_find_window(id);
    if(!win||win->is_system||win->owner_pid!=g_current_task->pid)return -1;
    if(!addr&&!size)return 1;
    if(!addr&&size==1)return win->gpu_video_frames;
    if(!addr&&size==2){
        TtyIrqGuard guard;
        for(auto& j:jobs)if(j.state==Job::Free)return 1;
        return 0;
    }
    VideoPresentControls request{};
    bool controls=size==sizeof(request);
    bool bgra=size==sizeof(BgraPresent);
    if((!bgra&&!controls&&size!=sizeof(VideoPresentSurface)&&size!=sizeof(VideoPresent))||
       !vcs_user_span(addr,size))return -1;
    if(bgra){
        BgraPresent page;
        memcpy(&page,(void*)addr,sizeof(page));
        if(!page.valid())return -1;
        request.source.frame={page.pixels,page.width,page.height,0,0,page.top,
                              page.width-page.right,page.height,page.width,page.canvasHeight};
    }else memcpy(&request,(void*)addr,size);
    if(controls&&(!GPU_RCS_ALPHA||!request.valid()))return -1;
    auto f=request.source.frame;
    auto token=request.source.token;
    bool direct=token!=0;
    if(size==sizeof(VideoPresentSurface)&&!direct)return -1;
    if((!bgra&&!f.valid())||f.canvas_w!=win->canvas_width||f.canvas_h!=win->canvas_height||
       win->buffer_pitch!=f.canvas_w*4)return -1;
    unsigned bytes=f.canvas_w*f.canvas_h*4;
    if(bytes>win->buffer_pages*PAGE_SIZE)return -1;
    Job* job=nullptr;
    {
        TtyIrqGuard guard;
        for(auto& j:jobs)if(j.state==Job::Free){
            job=&j;j.state=Job::Filling;break;
        }
    }
    if(!job)return -2;
    Job& j=*job;
    // Producer-owned Filling jobs are invisible to service(). Clearing can
    // hand off the kernel gate every 64 KiB without blocking desktop drawing.
    if(!j.input)j.input=gpu_alloc_video(staging_bytes,j.input_physical);
    if(!j.output)j.output=gpu_alloc_video(output_bytes,j.output_physical);
    if(!j.input||!j.output){release(j);return -1;}
    // Allocations may yield. Reacquire the window instead of retaining a
    // pointer across closure, resize or a process-exit cleanup.
    win=wm_find_window(id);
    if(!available()||!win||win->is_system||win->owner_pid!=g_current_task->pid||
       f.canvas_w!=win->canvas_width||f.canvas_h!=win->canvas_height||
       win->buffer_pitch!=f.canvas_w*4||bytes>win->buffer_pages*PAGE_SIZE){release(j);return -1;}
    if(direct){
        if(video_pool::ready)j.surface=video_pool::acquire(win->owner_pid,token,f.width,f.height);
        if(!j.surface){release(j);return -1;}
    }else if(bgra){
        if(!user_memory::user_range(f.pixels,f.width*f.height*4,false)){release(j);return -1;}
    }else if(!vcs_user_span(f.pixels,f.width*f.height*3/2)){release(j);return -1;}
    auto* pixels=(uint32_t*)j.output;
    // Only copy chrome and letterbox bars. The video rectangle is entirely
    // overwritten by the completed GPU image before publication.
    auto chrome=[&](unsigned off,unsigned count){
        if(!count)return;
        copy(pixels+off,win->buffer+off,count*4);
        // Round both edges when a cache line straddles the GPU clip.
        gpu_clflush_nofence(pixels+off,count*4);
    };
    chrome(0,f.y*f.canvas_w);
    chrome((f.y+f.h)*f.canvas_w,(f.canvas_h-f.y-f.h)*f.canvas_w);
    if(f.w!=f.canvas_w)for(unsigned y=f.y;y<f.y+f.h;++y){
        unsigned off=y*f.canvas_w,end=f.x+f.w;
        chrome(off,f.x);chrome(off+end,f.canvas_w-end);
    }
    j.layers=request.count;
    unsigned used=0;
    for(unsigned i=0;i<j.layers;++i){
        auto r=j.regions[i]=request.regions[i];
        auto* dst=j.input+input_bytes+used;
        for(unsigned y=0;y<r.h;++y)
            copy(dst+y*r.w*4,win->buffer+(r.y+y)*f.canvas_w+r.x,r.w*4);
        used+=(r.w*r.h*4+63)&~63u;
    }
    if(used)gpu_clflush_nofence(j.input+input_bytes,used);
    if(direct)gpu_mfence();
    else if(bgra){
        unsigned count=f.width*f.height*4;
        copy(j.input,(const void*)f.pixels,count);
        vcs_runtime::invalidate(j.input,count);
    }else{
        auto* src=(const uint8_t*)f.pixels;auto* dst=j.input;
        for(unsigned plane=0;plane<3;++plane){
            unsigned w=f.width>>(plane!=0),h=f.height>>(plane!=0),p=pitch(f.width)>>(plane!=0);
            if(w==p){copy(dst,src,w*h);dst+=w*h;src+=w*h;}
            else for(unsigned y=0;y<h;++y){copy(dst,src,w);dst+=p;src+=w;}
        }
        // Complete the CPU-to-GPU handoff before the job becomes visible,
        // including jobs superseded by a resize before the desktop draws them.
        vcs_runtime::invalidate(j.input,pitch(f.width)*f.height*3/2);
    }
    f.pixels=0;j.frame=f;j.pid=win->owner_pid;j.id=id;
    TtyIrqGuard guard;
    if(!++g_surface_publication)++g_surface_publication;
    j.revision=g_surface_publication;
    j.state=Job::Ready;
    g_needs_refresh=true;
    return 0;
}
// Run after retirement and before any scene snapshots. Never hold the
// window lock across a GPU wait. A newer CPU publication always wins.
static void service(){
    if(!available())return;
    Job* selected=nullptr;
    {
        TtyIrqGuard guard;
        for(auto& j:jobs){
            if(j.state!=Job::Published&&j.state!=Job::Ready)continue;
            Window* w=wm_find_window(j.id);
            if(!w||w->owner_pid!=j.pid){video_pool::drop(j.surface);j.state=Job::Free;continue;}
            auto& current=w->published[w->published_slot];
            if(j.state==Job::Published){
                // Frame retirement precedes service. No earlier captured
                // pointer may be reused until this boundary.
                if(current.video!=(uint32_t*)j.output)j.state=Job::Free;
                continue;
            }
            if(w->canvas_width!=j.frame.canvas_w||w->canvas_height!=j.frame.canvas_h||
               current.revision>=j.revision){video_pool::drop(j.surface);j.state=Job::Free;continue;}
            if(!selected||j.revision<selected->revision)selected=&j;
        }
        if(!selected)return;
        selected->state=Job::Drawing;
    }
    auto& j=*selected;auto& f=j.frame;
    if(!j.mapped){
        unsigned index=&j-jobs;
        if(!render_map(base+index*step,j.input,staging_bytes)||
           !render_map(target+index*target_step,j.output,output_bytes)){
            ready=false;video_pool::ready=false;return;
        }
        j.mapped=true;
    }
    // Retain the pin on an uncertain GPU retirement.
    if(!draw(j)){ready=false;video_pool::ready=false;return;}
    video_pool::drop(j.surface);
    TtyIrqGuard guard;
    Window* win=wm_find_window(j.id);
    if(win&&win->owner_pid==j.pid&&win->canvas_width==f.canvas_w&&win->canvas_height==f.canvas_h&&
       win->published[win->published_slot].revision<j.revision){
        unsigned next=1-win->published_slot;
        auto& slot=win->published[next];
        if(slot.retired_frame!=g_compositor_frame){
            slot.video=(uint32_t*)j.output;slot.width=f.canvas_w;slot.height=f.canvas_h;
            slot.revision=j.revision;
            win->published[win->published_slot].retired_frame=g_compositor_frame;
            win->published_slot=next;
            ++win->gpu_video_frames;
            j.state=Job::Published;
            wm_surface_damage_all(win);g_needs_refresh=true;return;
        }
    }
    j.state=Job::Free;
}
static void task_departed(unsigned){
    // An interrupted producer may not have published its PID yet. Request
    // collection whenever runtime backing exists; active clients still pin it.
    for(auto& j:jobs)if(j.input_physical||j.output_physical)cleanup_pending=true;
    for(unsigned i=0;i<video_pool::count;++i)
        if(!video_pool::boot_pinned(i)&&video_pool::physical[i])cleanup_pending=true;
}
static void release_pages(uint8_t*& pixels,uint64_t& physical,uint64_t bytes){
    render_retire_upload(pixels);++g_gpu_surface_epoch;
    free_phys_pages(physical,(bytes+4095)/4096);pixels=nullptr;physical=0;
}
// Existing frame boundary only, after service() retired jobs of closed windows.
// Reclaim at most one job or decode surface per frame: no allocation, clearing, GPU wait
// or reset here. Keep boot probes, active clients and uncertain DMA pinned.
static void collect(){
    if(!cleanup_pending||!available())return;
    TtyIrqGuard guard;
    if(__atomic_exchange_n(&vcs_runtime::lock,1,__ATOMIC_ACQUIRE))return;
    vcs_runtime::Unlock unlock;
    if(!vcs_runtime::retirement_ready()||!render_retirement_idle())return;
    for(auto& j:jobs)if(j.state!=Job::Free)return;
    for(auto& s:video_pool::surfaces)if(s.token||s.pid||s.readers)return;
    vcs_runtime::last_surface=0;
    for(unsigned i=0;i<slots;++i){auto& j=jobs[i];
        if(j.input_physical||j.output_physical){
            // Retire the pair together. A new producer must either reuse both
            // mappings or install both, even if it starts on the next frame.
            if(j.mapped&&(!render_unmap(base+i*step,staging_bytes)||
                          !render_unmap(target+i*target_step,output_bytes)))return;
            if(j.input_physical)release_pages(j.input,j.input_physical,staging_bytes);
            if(j.output_physical)release_pages(j.output,j.output_physical,output_bytes);
            j.mapped=false;return;
        }
    }
    for(unsigned i=0;i<video_pool::count;++i){
        if(video_pool::boot_pinned(i)||!video_pool::physical[i])continue;
        if(!gpu_video_unbind_decode(i))return;
        release_pages(video_pool::pixels[i],video_pool::physical[i],video_pool::stride);
        video_pool::surfaces[i]={};return;
    }
    cleanup_pending=false;
}
}
