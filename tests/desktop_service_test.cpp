#include <cassert>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <initializer_list>
#include "src/gui/desktop_protocol.h"
struct Window {int id;bool minimized;bool snip_overlay=false;};static Window windows[]={{1,false},{2,false}};
struct Framebuffer {unsigned width,height;};static Framebuffer framebuffer{8,4};static auto* fb=&framebuffer;
struct Task {int pid;};static Task task{7};static Task* g_current_task=&task;
static bool g_desktop_ready=true,g_needs_refresh;static uint64_t tsc_hz=1000000;
static int g_snip_owner;
static int g_snip_outline_owner;static SelectionOutline g_snip_outline{};
static uint32_t* g_wallpaper;static WallpaperConfig g_wallpaper_config{};
struct TtyIrqGuard {};
static void* kmalloc(uint64_t n){return malloc(n);}static void kfree(void* p){free(p);}
static constexpr uint64_t HHDM=0;
static uint64_t allocated_pages,returned_pages;
static uint64_t alloc_phys_pages(uint64_t pages){
    auto* pixels=aligned_alloc(4096,pages*4096);if(!pixels)return 0;
    memset(pixels,0,pages*4096);allocated_pages+=pages;return (uint64_t)pixels;
}
static void free_phys_pages(uint64_t physical,uint64_t pages){
    assert(physical&&!(physical%4096)&&pages);returned_pages+=pages;
    assert(returned_pages<=allocated_pages);free((void*)physical);
}
static uint64_t rdtsc_val(){static uint64_t t;return ++t;}
static Window* wm_find_window(int id){for(auto& w:windows)if(w.id==id)return &w;return nullptr;}
static void wm_dirty_add(int,int,int,int){}static void wm_damage_window_full(Window*){}static void wm_taskbar_damage(){}
#include "src/gui/desktop_service.h"
static bool capture(uint8_t* out){memset(out,0x77,8*4*4);return true;}
static bool cancel_during_capture(uint8_t*){assert(wm_desktop_control(&windows[0],CAPTURE_RELEASE,nullptr,0,0)==0);return true;}
static bool failed_dma(uint8_t*){g_desktop_capture.pinned=true;return false;}
int main(){
    auto* a=&windows[0];auto* b=&windows[1];WallpaperConfig config{"/home/test.png",WALL_FIT};
    SelectionOutline outline{1,1,6,3,2,0,4,1};
    auto publish=[&](const SelectionOutline& r,uint64_t offset=0,uint64_t bytes=sizeof(SelectionOutline)){
        return wm_desktop_control(a,SNIP_SET_SELECTION,(void*)&r,offset,bytes);
    };
    assert(publish(outline)==-1);a->snip_overlay=true;
    assert(publish(outline,1)==-1&&publish(outline,0,sizeof(outline)-1)==-1);
    for(auto bad:{SelectionOutline{-1,0,1,1},SelectionOutline{0,0,-1,1},SelectionOutline{0,0,9,1},
                 SelectionOutline{0,0,1,INT32_MAX},SelectionOutline{1,1,1,1,7,3,2,1}})assert(publish(bad)==-1);
    g_needs_refresh=false;assert(publish(outline)==0&&g_needs_refresh&&g_snip_outline_owner==a->id);
    assert(selection_outline_equal(g_snip_outline,outline));g_needs_refresh=false;
    assert(publish(outline)==0&&!g_needs_refresh);
    wm_desktop_close(a->id);assert(!g_snip_outline_owner&&!g_snip_outline.active());a->snip_overlay=false;
    uint32_t data[32];for(unsigned i=0;i<32;++i)data[i]=0xff000000|i;
    assert(wm_desktop_control(a,WALLPAPER_BEGIN,&config,0,sizeof(config))==0);
    assert(wm_desktop_control(b,WALLPAPER_WRITE,data,0,sizeof(data))==-1);
    assert(wm_desktop_control(a,WALLPAPER_COMMIT,nullptr,0,0)==-1);
    assert(wm_desktop_control(a,WALLPAPER_WRITE,data,4,sizeof(data))==-1);
    assert(wm_desktop_control(a,WALLPAPER_WRITE,data,0,sizeof(data))==sizeof(data));
    assert(wm_desktop_control(a,WALLPAPER_COMMIT,nullptr,0,0)==0);assert(!g_wallpaper);
    wm_desktop_close(a->id);wm_desktop_frame_begin();assert(g_wallpaper&&g_wallpaper[31]==data[31]);assert(g_wallpaper_config.mode==WALL_FIT);
    assert(wm_desktop_control(a,WALLPAPER_BEGIN,&config,0,sizeof(config))==0);wm_desktop_close(a->id);assert(!g_wallpaper_upload.pixels);
    g_desktop_compositor_pid=7;g_desktop_capture_hook=capture;
    assert(wm_desktop_control(a,CAPTURE_BEGIN,nullptr,0,0)==0&&a->minimized);
    assert(g_desktop_capture.pages==1&&!((uintptr_t)g_desktop_capture.pixels%4096));
    assert(wm_desktop_control(a,CAPTURE_READ,data,0,sizeof(data))==-1);
    assert(wm_desktop_control(b,CAPTURE_RELEASE,nullptr,0,0)==-1);
    wm_desktop_capture_frame();assert(!a->minimized&&g_desktop_capture.state==2);
    assert(wm_desktop_control(a,CAPTURE_READ,data,127,2)==-1);
    assert(wm_desktop_control(a,CAPTURE_READ,data,0,sizeof(data))==sizeof(data));assert(data[0]==0x77777777);
    assert(wm_desktop_control(a,CAPTURE_RELEASE,nullptr,0,0)==0&&!g_desktop_capture.allocation);
    assert(returned_pages==allocated_pages);
    wm_desktop_close(a->id);assert(returned_pages==allocated_pages);
    assert(wm_desktop_control(a,CAPTURE_BEGIN,nullptr,1,0)==0);wm_desktop_capture_frame();assert(a->minimized);
    assert(wm_desktop_control(a,CAPTURE_RELEASE,nullptr,1,0)==0&&a->minimized&&!g_desktop_capture.allocation);a->minimized=false;
    g_desktop_capture_hook=cancel_during_capture;
    assert(wm_desktop_control(a,CAPTURE_BEGIN,nullptr,0,0)==0);wm_desktop_capture_frame();wm_desktop_frame_begin();assert(!a->minimized&&!g_desktop_capture.allocation);
    g_desktop_capture_hook=failed_dma;
    auto returned_before_failure=returned_pages;
    assert(wm_desktop_control(a,CAPTURE_BEGIN,nullptr,0,0)==0);wm_desktop_capture_frame();assert(g_desktop_capture.state==3&&!a->minimized);
    assert(wm_desktop_control(a,CAPTURE_RELEASE,nullptr,0,0)==0);wm_desktop_frame_begin();assert(g_desktop_capture.pinned&&g_desktop_capture.allocation);
    assert(returned_pages==returned_before_failure&&g_desktop_capture.pages==1);
    assert(wm_desktop_control(a,CAPTURE_BEGIN,nullptr,0,0)==-1);
    // The host mock has no DMA: release only for sanitizer leak accounting.
    free_phys_pages((uint64_t)g_desktop_capture.allocation,g_desktop_capture.pages);g_desktop_capture={};
    assert(returned_pages==allocated_pages);
    kfree(g_wallpaper);
    puts("PASS: staged wallpaper lifetime, atomic frame publication, capture ownership/bounds and cancellation during capture");
}
