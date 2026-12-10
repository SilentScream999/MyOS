#ifndef WYZAR_DESKTOP_SERVICE_H
#define WYZAR_DESKTOP_SERVICE_H
// Transfers are bounded and owned by one live window. Only the compositor
// publishes wallpaper or samples a completed scene; no image or disk work here.
static int g_desktop_compositor_pid;
static bool (*g_desktop_capture_hook)(uint8_t*)=nullptr;
struct DesktopWallpaperUpload {int owner;uint32_t* pixels;uint64_t done;WallpaperConfig config;bool queued;};
static DesktopWallpaperUpload g_wallpaper_upload{};
struct DesktopCapture {int owner;void* allocation;uint8_t* pixels;unsigned state;bool pinned;uint64_t us;bool keep_hidden;uint64_t pages;};
static DesktopCapture g_desktop_capture{};
static void wm_desktop_capture_release(){
    auto& c=g_desktop_capture;
    if(c.state==4||c.pinned)return;
    // The copy fence has retired (or no copy was submitted). Return the exact
    // owned span, rather than retaining an image-sized hole in the heap.
    if(c.allocation)free_phys_pages((uint64_t)c.allocation-HHDM,c.pages);c={};
}
static void wm_desktop_close(int id){
    if(g_snip_owner==id)g_snip_owner=0;
    if(g_snip_outline_owner==id){g_snip_outline_owner=0;g_snip_outline={};}
    if(g_wallpaper_upload.owner==id){
        if(g_wallpaper_upload.queued)g_wallpaper_upload.owner=-1;
        else{kfree(g_wallpaper_upload.pixels);g_wallpaper_upload={};}
    }
    if(g_desktop_capture.owner==id){g_desktop_capture.owner=0;wm_desktop_capture_release();}
}
static void wm_desktop_frame_begin(){
    if(!g_desktop_capture.owner)wm_desktop_capture_release();
    if(!g_wallpaper_upload.queued)return;
    uint32_t* old;
    {TtyIrqGuard guard;
        if(!g_wallpaper_upload.queued)return;
        old=g_wallpaper;g_wallpaper=g_wallpaper_upload.pixels;
        g_wallpaper_config=g_wallpaper_upload.config;g_wallpaper_upload={};
        wm_dirty_add(0,fb->width-1,0,fb->height-1);g_needs_refresh=true;
    }
    kfree(old);
}
static void wm_desktop_capture_frame(){
    auto& c=g_desktop_capture;
    if(c.state!=1||!g_current_task||g_current_task->pid!=g_desktop_compositor_pid)return;
    {TtyIrqGuard guard;if(c.state!=1)return;c.state=4;}
    int owner=c.owner;
    uint64_t start=rdtsc_val();bool ok=g_desktop_capture_hook&&g_desktop_capture_hook(c.pixels);
    {TtyIrqGuard guard;c.us=tsc_hz?(rdtsc_val()-start)*1000000/tsc_hz:0;c.state=ok?2:3;
        if(!c.keep_hidden)if(auto* win=wm_find_window(owner)){win->minimized=false;wm_damage_window_full(win);g_needs_refresh=true;}}
}
static int64_t wm_desktop_control(Window* win,unsigned op,void* data,uint64_t offset,uint64_t bytes){
    if(!win||!fb||!g_desktop_ready)return -1;
    if(!fb->width||!fb->height||fb->width>16384||fb->height>16384)return -1;
    uint64_t count=(uint64_t)fb->width*fb->height*4;
    auto& u=g_wallpaper_upload;auto& c=g_desktop_capture;
    if(op==SNIP_SET_SELECTION){
        if(!win->snip_overlay||offset||bytes!=sizeof(SelectionOutline)||!data)return -1;
        SelectionOutline next=*(const SelectionOutline*)data;
        if(!next.valid(fb->width,fb->height))return -1;
        TtyIrqGuard guard;
        if(g_snip_outline_owner==win->id&&selection_outline_equal(g_snip_outline,next))return 0;
        g_snip_outline_owner=win->id;g_snip_outline=next;g_needs_refresh=true;return 0;
    }
    if(op==DESKTOP_INFO){
        if(bytes!=sizeof(DesktopInfo)||!data)return -1;
        TtyIrqGuard guard;*(DesktopInfo*)data={(uint32_t)fb->width,(uint32_t)fb->height,u.owner==win->id?1u:0u,
            c.owner==win->id?(c.state==4?1:c.state):0,c.us,g_wallpaper_config};return 0;
    }
    if(op==WALLPAPER_BEGIN){
        if(bytes!=sizeof(WallpaperConfig)||!data||u.owner||count/4>DESKTOP_MAX_PIXELS)return -1;
        WallpaperConfig config=*(WallpaperConfig*)data;
        unsigned n=0;while(n<256&&config.path[n]){if((unsigned char)config.path[n]<32)return -1;++n;}
        if(!n||n==256||config.path[0]!='/'||config.mode>WALL_CENTER)return -1;
        auto* pixels=(uint32_t*)kmalloc(count);if(!pixels)return -1;
        TtyIrqGuard guard;if(u.owner){kfree(pixels);return -1;}
        u={win->id,pixels,0,config,false};return 0;
    }
    if(op==WALLPAPER_WRITE){
        TtyIrqGuard guard;
        if(u.owner!=win->id||u.queued||!data||!bytes||bytes>DESKTOP_CHUNK||offset!=u.done||offset>count||bytes>count-offset)return -1;
        memcpy((uint8_t*)u.pixels+offset,data,bytes);u.done+=bytes;return bytes;
    }
    if(op==WALLPAPER_COMMIT){
        TtyIrqGuard guard;
        if(u.owner!=win->id||u.done!=count||u.queued)return -1;
        u.queued=true;g_needs_refresh=true;return 0;
    }
    if(op==WALLPAPER_CANCEL){
        TtyIrqGuard guard;
        if(u.owner!=win->id||u.queued)return -1;
        kfree(u.pixels);u={};return 0;
    }
    if(op==CAPTURE_BEGIN){
        if(c.allocation||count/4>DESKTOP_MAX_PIXELS||offset>1)return -1;
        uint64_t pages=(count+4095)/4096,physical=alloc_phys_pages(pages);
        if(!physical)return -1;
        auto* allocation=(uint8_t*)(HHDM+physical);
        TtyIrqGuard guard;if(c.allocation){free_phys_pages(physical,pages);return -1;}
        c={win->id,allocation,allocation,1,false,0,offset==1,pages};
        if(offset==1)g_snip_owner=win->id;
        wm_damage_window_full(win);win->minimized=true;wm_taskbar_damage();g_needs_refresh=true;return 0;
    }
    if(op==CAPTURE_READ){
        TtyIrqGuard guard;
        if(c.owner!=win->id||c.state!=2||!data||!bytes||bytes>DESKTOP_CHUNK||offset>count||bytes>count-offset)return -1;
        memcpy(data,c.pixels+offset,bytes);return bytes;
    }
    if(op==CAPTURE_RELEASE){
        TtyIrqGuard guard;
        if(c.owner!=win->id)return -1;
        if(offset!=1&&g_snip_owner==win->id)g_snip_owner=0;
        if(offset!=1)if(auto* owner=wm_find_window(c.owner)){owner->minimized=false;wm_damage_window_full(owner);g_needs_refresh=true;}
        c.owner=0;wm_desktop_capture_release();return 0;
    }
    return -1;
}
#endif
