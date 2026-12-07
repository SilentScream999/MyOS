#pragma once
#include "../core/video_present.h"

// Only the desktop task submits RCS work. The player hands off a copy so
// FFmpeg can immediately recycle its frame. No user mapping enters PPGTT.
namespace gpu_video {
// Current frame, retiring frame, next draw and producer. No target is
// writable again until the compositor has retired its last reader.
constexpr unsigned slots=4;
constexpr uint32_t base=0x50000000,step=0x400000,target=base+slots*step,target_step=0x800000;
constexpr unsigned input_bytes=1920*1080*3/2,output_bytes=1920*1080*4;
struct Job {
    VideoPresent frame;
    uint8_t* input;
    uint8_t* output;
    uint64_t revision;
    unsigned pid;
    int id;
    enum State {Free,Filling,Ready,Drawing,Published} state;
};
static Job jobs[slots];
static_assert(input_bytes<=step&&output_bytes<=target_step);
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
    d.linear=true;d.sample={0,0,(int)f.width,(int)f.height};d.video_matrix=f.matrix;
    if(!render_texture(d))return false;
    vcs_runtime::invalidate(j.output,f.canvas_w*f.canvas_h*4);
    return true;
}
// Exercise both chroma channels and a scaled luma edge. A wrong format,
// binding or color matrix disables this optional path.
static bool probe(){
    if(g_igpu.devid!=0x5916)return true;
    for(unsigned i=0;i<slots;++i){
        auto& j=jobs[i];
        j.input=gpu_alloc_aligned(input_bytes);
        j.output=gpu_alloc_aligned(output_bytes);
        if(!j.input||!j.output||!render_map(base+i*step,j.input,input_bytes)||
           !render_map(target+i*target_step,j.output,output_bytes))return true;
        vcs_runtime::invalidate(j.output,output_bytes);
    }
    Job& j=jobs[0];auto* output=j.output;
    for(unsigned m=1;m<=4;++m){
        j.frame={0,16,8,m,0,0,32,16,32,16};
        for(unsigned y=0;y<8;++y)for(unsigned x=0;x<16;++x)
            j.input[y*128+x]=x<8?80:160;
        memset(j.input+1024,152,256);memset(j.input+1280,104,256);
        vcs_runtime::invalidate(j.input,1536);
        if(!draw(j))return false;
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
    ready=true;
    print((char*)"GPU: Gen9 I420 conversion and bilinear scaling PASSED");
    return true;
}
static bool available(){return ready&&g_render_ready&&g_gpu_ready&&!g_gpu_quarantine_sources&&g_gpu_render_hook;}
static void release(Job& j){TtyIrqGuard guard;j.state=Job::Free;}
static int64_t publish(int id,uint64_t addr,uint64_t size){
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
    VideoPresent f{};
    if(size!=sizeof(f)||!vcs_user_span(addr,size))return -1;
    memcpy(&f,(void*)addr,size);
    if(!f.valid()||f.canvas_w!=win->canvas_width||f.canvas_h!=win->canvas_height||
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
    if(!vcs_user_span(f.pixels,f.width*f.height*3/2)){release(j);return -1;}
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
    auto* src=(const uint8_t*)f.pixels;auto* dst=j.input;
    for(unsigned plane=0;plane<3;++plane){
        unsigned w=f.width>>(plane!=0),h=f.height>>(plane!=0),p=pitch(f.width)>>(plane!=0);
        if(w==p){copy(dst,src,w*h);dst+=w*h;src+=w*h;}
        else for(unsigned y=0;y<h;++y){copy(dst,src,w);dst+=p;src+=w;}
    }
    // Complete the CPU-to-GPU handoff before the job becomes visible,
    // including jobs superseded by a resize before the desktop draws them.
    vcs_runtime::invalidate(j.input,pitch(f.width)*f.height*3/2);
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
            if(!w||w->owner_pid!=j.pid){j.state=Job::Free;continue;}
            auto& current=w->published[w->published_slot];
            if(j.state==Job::Published){
                // Frame retirement precedes service. No earlier captured
                // pointer may be reused until this boundary.
                if(current.video!=(uint32_t*)j.output)j.state=Job::Free;
                continue;
            }
            if(w->canvas_width!=j.frame.canvas_w||w->canvas_height!=j.frame.canvas_h||
               current.revision>=j.revision){j.state=Job::Free;continue;}
            if(!selected||j.revision<selected->revision)selected=&j;
        }
        if(!selected)return;
        selected->state=Job::Drawing;
    }
    auto& j=*selected;auto& f=j.frame;
    if(!draw(j)){ready=false;release(j);return;}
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
}
