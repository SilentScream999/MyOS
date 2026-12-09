#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "src/drivers/gpu_render_commands.h"
#include "src/drivers/gpu_cmds.h"
constexpr unsigned PAGE_SIZE=4096;
#include "src/gui/published_pixels.h"
struct TtyIrqGuard {};
struct Window{
    bool is_system;
    unsigned owner_pid,canvas_width,canvas_height,buffer_pitch,buffer_pages;
    uint32_t* buffer;
    PublishedPixels published[2];
    unsigned published_slot;
    uint64_t gpu_video_frames;
};
static uint32_t canvas[64*32];
static Window win{false,7,64,32,256,2,canvas};
static bool closed,g_needs_refresh,g_gpu_quarantine_sources;
static bool g_render_ready=true,g_gpu_ready=true,g_gpu_render_hook=true;
static struct {unsigned devid;} g_igpu{0x5916};
static struct Task {unsigned pid;} task{7},*g_current_task=&task;
static unsigned g_compositor_frame=1,g_gpu_surface_epoch,g_surface_publication;
static Window* wm_find_window(int id){return !closed&&id==5?&win:nullptr;}
static void wm_surface_damage_all(Window*){}
static void* kmalloc(size_t n){return malloc(n);}
static void kfree(void* p){free(p);}
static bool vcs_user_span(uint64_t a,unsigned n){return a>4096&&n<=1920*1080*3/2;}
static uint8_t* gpu_alloc_aligned(unsigned n){return (uint8_t*)calloc(n,1);}
static unsigned lazy_allocations;
static bool close_during_allocation;
static uint8_t* gpu_alloc_video(unsigned n){
    ++lazy_allocations;
    if(close_during_allocation)closed=true;
    return gpu_alloc_aligned(n);
}
static bool render_reserve(uint64_t,unsigned){return true;}
static bool render_map(uint64_t,uint8_t*,unsigned){return true;}
static void gpu_log_hex(const char*,unsigned){}
static void print(char*){}
static bool render_texture(const GpuTextureDraw&);
namespace vcs_runtime { static void invalidate(uint8_t*,unsigned){} }
#define GPU_RCS_ALPHA 1
#include "src/drivers/gpu_video_present.h"
static unsigned blends;
static bool pass=true;
static bool render_texture(const GpuTextureDraw& draw){
    using namespace gpu_video;
    uint32_t batch[1024];
    assert(gpu_build_texture_batch(batch,0x100000,draw));
    // Emulate only a finished target. The physical probe verifies shader colors.
    unsigned index=(draw.destination.address-target)/target_step;
    assert(index<slots&&draw.destination.address==target+index*target_step);
    auto& rect=draw.clip;
    if(draw.blend){
        assert(draw.source.address==base+index*step+input_bytes);
        assert(draw.source.pitch==24&&rect.x1==10&&rect.y1==4);
        assert(jobs[index].input[input_bytes]==0x55);
        ++blends;
    }
    for(int y=rect.y1;y<rect.y2;++y)
        memset(jobs[index].output+y*draw.destination.pitch+rect.x1*4,0x7b,(rect.x2-rect.x1)*4);
    return pass;
}
int main(){
    using namespace gpu_video;
    assert(probe()&&!ready); // Deliberately incorrect probe pixels.
    assert(jobs[0].input&&jobs[0].output);
    for(unsigned i=1;i<slots;++i)assert(!jobs[i].input&&!jobs[i].output);
    assert(lazy_allocations==0);
    ready=true;
    memset(canvas,0x55,sizeof(canvas));
    uint8_t planes[24*16*3/2];memset(planes,0x33,sizeof(planes));
    VideoPresent f{(uintptr_t)planes,24,16,1,7,2,48,28,64,32};
    auto send=[&](){return publish(5,(uintptr_t)&f,sizeof(f));};
    assert(publish(5,0,0)==1);
    f.x=UINT32_MAX;assert(send()==-1);f.x=7;
    task.pid=8;assert(send()==-1);task.pid=7;
    assert(!send());
    close_during_allocation=true;
    assert(send()==-1&&jobs[1].state==Job::Free);
    close_during_allocation=closed=false;
    for(unsigned i=1;i<slots;++i)assert(!send());
    assert(lazy_allocations==2*(slots-1));
    assert(send()==-2&&publish(5,0,2)==0);
    memset(planes,0,sizeof(planes));
    assert(jobs[0].input[128*16+64*8]==0x33);
    service();assert(win.gpu_video_frames==1);
    PublishedFrame capture{};
    auto& displayed=capture.sample(g_compositor_frame,win.published[win.published_slot]);
    auto* pixels=displayed.pixels;
    assert(pixels==(uint32_t*)jobs[0].output);
    assert(mapped_source(pixels,displayed.revision)==target);
    assert(!mapped_source(pixels,displayed.revision+1));
    assert(send()==-2);
    for(unsigned y=0;y<32;++y)for(unsigned x=0;x<64;++x)
        assert(pixels[y*64+x]==(x>=7&&x<55&&y>=2&&y<30?0x7b7b7b7bu:0x55555555u));
    // A normal CPU publication supersedes all older queued jobs.
    win.published[win.published_slot].video=nullptr;
    win.published[win.published_slot].revision=++g_surface_publication;
    assert(capture.sample(g_compositor_frame,win.published[win.published_slot]).pixels==pixels);
    ++g_compositor_frame;
    service();assert(win.gpu_video_frames==1);
    assert(!send());win.canvas_width=63;service();assert(win.gpu_video_frames==1);win.canvas_width=64;
    assert(!send());closed=true;service();closed=false;assert(win.gpu_video_frames==1);
    for(unsigned i=0;i<600;++i){
        ++g_compositor_frame;assert(publish(5,0,2)==1&&!send());service();
        auto& current=win.published[win.published_slot];
        assert(mapped_source(current.video,current.revision));
    }
    assert(publish(5,0,1)==601);
    assert(lazy_allocations==2*(slots-1)); // no allocation during 600 frames
    video_pool::ready=true;
    auto& s=video_pool::surfaces[2];s={77,7,32,16,0};
    video_pool::pixels[2]=gpu_alloc_aligned(video_pool::stride);
    VideoPresentSurface direct{f,77};direct.frame.pixels=0;
    auto submit=[&](){return publish(5,(uintptr_t)&direct,sizeof(direct));};
    s.pid=8;assert(submit()==-1);s.pid=7;
    s.w=16;assert(submit()==-1);s.w=32;
    assert(!submit()&&s.readers==1);
    closed=true;service();closed=false;assert(!s.readers);
    ++g_compositor_frame;assert(!submit()&&s.readers==1);
    s.token=0;service();assert(!s.readers&&win.gpu_video_frames==602);
    assert(submit()==-1);
    VideoPresentControls ui{direct,1,{{10,4,6,3}}};
    auto overlay=[&](){return publish(5,(uintptr_t)&ui,sizeof(ui));};
    s.token=77;
    ui.count=4;assert(overlay()==-1);ui.count=1;
    ui.regions[0].x=UINT32_MAX;assert(overlay()==-1&&!s.readers);ui.regions[0].x=10;
    ++g_compositor_frame;assert(!overlay()&&s.readers==1);
    canvas[4*64+10]=0;service();assert(blends==1&&!s.readers);
    canvas[4*64+10]=0x55555555;ui.source={f,0};
    ++g_compositor_frame;assert(!overlay());service();assert(blends==2);
    ++g_compositor_frame;assert(!send());service();assert(blends==2);
    ++g_compositor_frame;assert(!send());pass=false;service();assert(send()==-1);
    for(auto& j:jobs){free(j.input);free(j.output);}
    for(auto* p:video_pool::pixels)free(p);
    for(auto& s:win.published)free(s.allocation);
    puts("PASS: video queue ownership, snapshot rotation, clipping, fallback and stale-frame rejection");
}
