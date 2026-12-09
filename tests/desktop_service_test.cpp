#include <cassert>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include "src/gui/desktop_protocol.h"
struct Window {int id;bool minimized;};static Window windows[]={{1,false},{2,false}};
struct Framebuffer {unsigned width,height;};static Framebuffer framebuffer{8,4};static auto* fb=&framebuffer;
struct Task {int pid;};static Task task{7};static Task* g_current_task=&task;
static bool g_desktop_ready=true,g_needs_refresh;static uint64_t tsc_hz=1000000;
static int g_snip_owner;
static uint32_t* g_wallpaper;static WallpaperConfig g_wallpaper_config{};
struct TtyIrqGuard {};
static void* kmalloc(uint64_t n){return malloc(n);}static void kfree(void* p){free(p);}
static uint64_t rdtsc_val(){static uint64_t t;return ++t;}
static Window* wm_find_window(int id){for(auto& w:windows)if(w.id==id)return &w;return nullptr;}
static void wm_dirty_add(int,int,int,int){}static void wm_damage_window_full(Window*){}static void wm_taskbar_damage(){}
#include "src/gui/desktop_service.h"
static bool capture(uint8_t* out){memset(out,0x77,8*4*4);return true;}
static bool cancel_during_capture(uint8_t*){assert(wm_desktop_control(&windows[0],CAPTURE_RELEASE,nullptr,0,0)==0);return true;}
static bool failed_dma(uint8_t*){g_desktop_capture.pinned=true;return false;}
int main(){
    auto* a=&windows[0];auto* b=&windows[1];WallpaperConfig config{"/home/test.png",WALL_FIT};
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
    assert(wm_desktop_control(a,CAPTURE_READ,data,0,sizeof(data))==-1);
    assert(wm_desktop_control(b,CAPTURE_RELEASE,nullptr,0,0)==-1);
    wm_desktop_capture_frame();assert(!a->minimized&&g_desktop_capture.state==2);
    assert(wm_desktop_control(a,CAPTURE_READ,data,127,2)==-1);
    assert(wm_desktop_control(a,CAPTURE_READ,data,0,sizeof(data))==sizeof(data));assert(data[0]==0x77777777);
    assert(wm_desktop_control(a,CAPTURE_RELEASE,nullptr,0,0)==0&&!g_desktop_capture.allocation);
    assert(wm_desktop_control(a,CAPTURE_BEGIN,nullptr,1,0)==0);wm_desktop_capture_frame();assert(a->minimized);
    assert(wm_desktop_control(a,CAPTURE_RELEASE,nullptr,1,0)==0&&a->minimized&&!g_desktop_capture.allocation);a->minimized=false;
    g_desktop_capture_hook=cancel_during_capture;
    assert(wm_desktop_control(a,CAPTURE_BEGIN,nullptr,0,0)==0);wm_desktop_capture_frame();wm_desktop_frame_begin();assert(!a->minimized&&!g_desktop_capture.allocation);
    g_desktop_capture_hook=failed_dma;
    assert(wm_desktop_control(a,CAPTURE_BEGIN,nullptr,0,0)==0);wm_desktop_capture_frame();assert(g_desktop_capture.state==3&&!a->minimized);
    assert(wm_desktop_control(a,CAPTURE_RELEASE,nullptr,0,0)==0);wm_desktop_frame_begin();assert(g_desktop_capture.pinned&&g_desktop_capture.allocation);
    assert(wm_desktop_control(a,CAPTURE_BEGIN,nullptr,0,0)==-1);
    // The host mock has no DMA: release only for sanitizer leak accounting.
    free(g_desktop_capture.allocation);g_desktop_capture={};
    kfree(g_wallpaper);
    puts("PASS: staged wallpaper lifetime, atomic frame publication, capture ownership/bounds and cancellation during capture");
}
