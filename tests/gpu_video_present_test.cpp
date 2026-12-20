#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include "src/drivers/gpu_render_commands.h"
#include "src/drivers/gpu_cmds.h"
constexpr unsigned PAGE_SIZE=4096;
#include "src/gui/published_pixels.h"
struct TtyIrqGuard {};
static void (*waiter)();
static void sleep_ms(unsigned){assert(waiter);waiter();}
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
static unsigned page_frees,unmaps,decode_unmaps;
static bool rcs_idle=true,vcs_idle=true,unmap_ok=true,map_ok=true;
static std::map<uint64_t,uint8_t*> bindings;
static bool close_during_allocation;
static uint8_t* gpu_alloc_video(unsigned n,uint64_t& physical){
    ++lazy_allocations;
    if(close_during_allocation)closed=true;
    auto* pixels=gpu_alloc_aligned(n);physical=(uintptr_t)pixels;return pixels;
}
static bool render_reserve(uint64_t,unsigned){return true;}
static bool render_map(uint64_t address,uint8_t* pixels,unsigned){if(!map_ok)return false;bindings[address]=pixels;return true;}
static bool render_unmap(uint64_t address,unsigned){++unmaps;if(!unmap_ok)return false;bindings.erase(address);return true;}
static bool render_retirement_idle(){return rcs_idle;}
static void render_retire_upload(const void*){}
static void free_phys_pages(uint64_t physical,unsigned){
    assert(rcs_idle&&vcs_idle);for(auto& item:bindings)assert((uintptr_t)item.second!=physical);
    ++page_frees;free((void*)physical);
}
static bool gpu_video_unbind_decode(unsigned);
static void gpu_log_hex(const char*,unsigned){}
static void print(char*){}
static bool render_texture(const GpuTextureDraw&);
namespace vcs_runtime {
    static unsigned lock,last_surface;
    static void invalidate(uint8_t*,unsigned){}
    static bool retirement_ready(){return vcs_idle;}
    struct Unlock{~Unlock(){lock=0;}};
}
#define GPU_RCS_ALPHA 1
namespace user_memory {
static bool user_range(uint64_t address,uint64_t size,bool write){
    return !write && address>4096 && size<=1920*1080*3/2;
}
}
#include "src/drivers/gpu_video_present.h"
static bool gpu_video_unbind_decode(unsigned index){
    ++decode_unmaps;
    if(video_pool::mapped[index]&&!render_unmap(video_pool::va+index*video_pool::stride,video_pool::stride))return false;
    video_pool::mapped[index]=false;return true;
}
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
    {
        PublishedPixels older{},latest{};
        older.width=latest.width=900;
        older.height=latest.height=604;
        older.revision=latest.baseRevision=17;
        latest.damageTop=578;latest.damageEnd=604;
        uint32_t first=578,end=604;
        latest.copyRange(older,900,604,first,end);
        assert(first==578&&end==604);
        first=40;end=60;
        latest.copyRange(older,900,604,first,end);
        assert(first==40&&end==604);
        first=578;
        latest.copyRange(older,920,604,first,end);
        assert(first==0&&end==604);
        older.revision=16;first=578;
        latest.copyRange(older,900,604,first,end);
        assert(first==0&&end==604);
    }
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
    // Rebinding after S3 must not discard queued frames or reader ownership,
    // allocate new pixels or rerun a destructive color probe over them.
    unsigned saved_allocations=lazy_allocations;
    auto saved_bindings=bindings;
    Job::State saved_states[slots];
    for(unsigned i=0;i<slots;++i)saved_states[i]=jobs[i].state;
    bindings.clear();
    assert(restore_mappings()&&lazy_allocations==saved_allocations&&s.readers==1);
    for(auto& item:saved_bindings)assert(bindings[item.first]==item.second);
    for(unsigned i=0;i<slots;++i)assert(jobs[i].state==saved_states[i]);
    map_ok=false;assert(!restore_mappings()&&s.readers==1);map_ok=true;
    sleeping=true;
    waiter=[](){assert(gpu_video::sleeping);gpu_video::sleeping=false;};
    assert(publish(5,0,1)==601); // Queries wait until the resume gate opens.
    closed=true;service();closed=false;assert(!s.readers);
    ++g_compositor_frame;assert(!submit()&&s.readers==1);
    s.token=0;service();assert(!s.readers&&win.gpu_video_frames==602);
    bindings.clear();
    assert(restore_mappings()&&bindings[video_pool::va+2*video_pool::stride]==video_pool::pixels[2]);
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
    {
        uint32_t page[64*19]{};
        BgraPresent layer{(uintptr_t)page,64,19,6,32,12,0};
        auto present=[&]{return publish(5,(uintptr_t)&layer,sizeof(layer));};
        layer.top=UINT32_MAX;assert(present()==-1);layer.top=6;
        layer.right=64;assert(present()==-1);layer.right=12;
        layer.pixels=1;assert(present()==-1);layer.pixels=(uintptr_t)page;
        ++g_compositor_frame;
        assert(!present());service();
        auto* displayed=win.published[win.published_slot].video;
        assert(displayed && displayed[6*64]==0x7b7b7b7b);
        assert(displayed[6*64+52]==canvas[6*64+52] && displayed[0]==canvas[0]);
    }
    // Closed playback releases runtime backing only after all frame/engine
    // readers retire. Boot-tested backing remains available for the next run.
    closed=true;++g_compositor_frame;service();
    s.token=0;s.pid=0;video_pool::physical[2]=(uintptr_t)video_pool::pixels[2];
    for(unsigned index:{1u,15u}){
        video_pool::pixels[index]=gpu_alloc_aligned(video_pool::stride);
        video_pool::physical[index]=(uintptr_t)video_pool::pixels[index];
    }
    auto* boot_decode=video_pool::pixels[1];auto* boot_prediction=video_pool::pixels[15];
    auto* boot_input=jobs[0].input;auto* boot_output=jobs[0].output;
    task_departed(7);assert(cleanup_pending);
    auto before=page_frees;rcs_idle=false;collect();assert(page_frees==before);
    rcs_idle=true;vcs_idle=false;collect();assert(page_frees==before);vcs_idle=true;
    vcs_runtime::lock=1;collect();assert(page_frees==before);vcs_runtime::lock=0;
    s.readers=1;collect();assert(page_frees==before);s.readers=0;
    jobs[1].state=Job::Filling;collect();assert(page_frees==before);jobs[1].state=Job::Free;
    unmap_ok=false;collect();assert(page_frees==before);unmap_ok=true;
    unsigned iterations=0;
    while(cleanup_pending){auto freed=page_frees;collect();assert(page_frees-freed<=2&&++iterations<32);}
    assert(page_frees-before==2*(slots-1)+1&&!video_pool::pixels[2]&&!video_pool::mapped[2]);
    assert(video_pool::pixels[1]==boot_decode&&video_pool::pixels[15]==boot_prediction);
    assert(jobs[0].input==boot_input&&jobs[0].output==boot_output&&jobs[0].mapped);
    for(unsigned i=1;i<slots;++i)assert(!jobs[i].input&&!jobs[i].output&&!jobs[i].mapped);
    closed=false;
    // A producer can restart between cleanup frames. Its pair must be mapped
    // again; collection cannot free it while the job or another client is live.
    for(unsigned cycle=0;cycle<4;++cycle){
        for(unsigned i=0;i<slots;++i)assert(!send());
        ++g_compositor_frame;service();
        for(unsigned i=1;i<slots;++i)assert(jobs[i].input&&jobs[i].output);
        closed=true;++g_compositor_frame;service();task_departed(7);
        collect();assert(!jobs[1].input&&!jobs[1].output&&!jobs[1].mapped);
        closed=false;assert(!send()); // boot slot 0; it now pins the remaining jobs
        before=page_frees;collect();assert(page_frees==before);
        ++g_compositor_frame;service();closed=true;++g_compositor_frame;service();
        while(cleanup_pending)collect();closed=false;
    }
    ++g_compositor_frame;assert(!send()&&!send());assert(jobs[1].input_physical);
    pass=false;service();assert(send()==-1);
    task_departed(7);before=page_frees;collect();assert(page_frees==before); // failure pins every span
    for(auto& j:jobs){free(j.input);free(j.output);}
    for(auto* p:video_pool::pixels)free(p);
    for(auto& s:win.published)free(s.allocation);
    puts("PASS: video queue ownership, repeated active close/reopen, bounded retirement, boot pins, reader/engine/lock/failure retention and mapping reuse");
}
