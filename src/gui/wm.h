#include "../core/network_abi.h"
#ifndef WM_H
#define WM_H
#include "../drivers/gb203_monitor.h"

#include <stdint.h>
#include <stddef.h>
#include "app.h"
#include "graphics.h"
#include "framebufferstuff.h"
#include "heap.h"
#include "mouse.h"
#include "string.h"
#include "surface.h"
#include "visibility.h"
#include "gpu_compositor.h"
#include "gpu_deferred_alpha.h"
#include "published_pixels.h"
#include "gpu_occlusion_metrics.h"
#include "window_alpha.h"
#include "window_glass.h"
#include "alpha_renderer.h"
#include "smp_compositor.h"
#include "../drivers/gb203_damage.h"
#include "window_shadow.h"
#include "start_menu_repair.h"
#include "title_bar.h"
#include "gpu_presentation.h"
#include "../core/frame_gap_trace.h"

#include "font8x8_basic.h"
#include "ui_font.h"
#include "truetype.h"
#include "resources.h"
#include "start_menu_list.h"
#include "start_panel_layout.h"
#include "start_menu_icons.h"
#include "start_button_visuals.h"
#include "wyzar_logo.h"
#include "wiz_icon.h"
#include "caret_blink.h"
#include "window_resize.h"
#include "window_input.h"
#include "relative_input.h"
static bool wm_fullscreen_active();
static uint32_t wm_effective_taskbar_h();
static bool wm_relative_active();
static bool wm_taskbar_popup_open();
static void wm_relative_release();
#include "window_decorations.h"
#include "window_overlay.h"
#include "overlay_renderer.h"
#include "power_icons.h"
#include "volume_popup.h"
#include "battery_icon.h"
#include "wifi_icon.h"
#include "desktop_protocol.h"
static void wm_desktop_close(int id);
static bool g_snip_requested=false;
static uint32_t g_snip_target_pid=0;
static int g_snip_owner=0;
static int g_snip_outline_owner=0;
static SelectionOutline g_snip_outline{};
#include "../drivers/audio_volume.h"
#include "../drivers/battery.h"
#include "clipboard_icons.h"
#include "text_clipboard.h"
#include "../core/file_exchange.h"
static FileExchange g_file_exchange{kmalloc,kfree};
static bool wm_file_drag_can_begin(int id);
static void wm_file_drag_route(bool released);

void* image_allocate(uint64_t size) { return kmalloc(size); }
void image_deallocate(void* pointer) { kfree(pointer); }

static resources::Catalog g_empty_catalog{};
static resources::Catalog* g_resources_catalog = &g_empty_catalog;
static uint64_t g_decoration_epoch=1;
static volatile bool g_resources_requested = true;
static volatile bool g_resources_refresh = true;
static uint64_t g_resource_demand_generation = 0;
static uint64_t g_resource_refresh_ticks = 0;
static unsigned g_resource_readers = 0;
// Publication waits for readers to finish. Readers never wait or touch disk.
struct ResourceRead {
    ResourceRead() { __atomic_add_fetch(&g_resource_readers, 1u, __ATOMIC_ACQUIRE); }
    ~ResourceRead() { __atomic_sub_fetch(&g_resource_readers, 1u, __ATOMIC_RELEASE); }
};
static inline uint64_t rdtsc_val();
extern uint64_t tsc_hz;
static bool g_resource_cooperative=false;
static uint64_t g_resource_slice_started=0;
static void wm_resource_checkpoint(){
    if(!g_resource_cooperative || !tsc_hz)return;
    uint64_t now=rdtsc_val();
    if(now-g_resource_slice_started<tsc_hz/2000)return;
    task_sleep_ms(1);
    g_resource_slice_started=rdtsc_val();
}

static uint8_t* wm_resource_read(const char* path, uint64_t limit, uint64_t* size) {
    wm_resource_checkpoint();
    file f{}; *size=0;
    if (vfs_open(path,0,&f)!=0) return nullptr;
    uint64_t count=f.vn->size;
    uint8_t* data=f.vn->type==VnodeType::FILE && count && count<=limit ? (uint8_t*)kmalloc(count) : nullptr;
    uint64_t loaded=0,started=rdtsc_val();
    while (data && loaded<count && rdtsc_val()-started<_usb_tsc_hz()*15) {
        uint64_t chunk=count-loaded; if (chunk>65536) chunk=65536;
        if (vfs_read(&f,data+loaded,chunk)!=chunk) break;
        loaded+=chunk;
        wm_resource_checkpoint();
    }
    vfs_close(&f);
    if (!data || loaded!=count) { kfree(data); return nullptr; }
    *size=count; return data;
}
// Ranged read for .wiz metadata: fetches only `len` bytes at `offset`, so the
// desktop can read a name and icon from a package without loading all of it.
// len == 0 just reports the file size.
static bool wm_resource_range(const char* path, uint64_t offset, void* buffer, uint64_t len, uint64_t* total) {
    wm_resource_checkpoint();
    file f{};
    if (vfs_open(path,0,&f)!=0) return false;
    bool ok=f.vn->type==VnodeType::FILE;
    if (ok) *total=f.vn->size;
    if (ok && len) {
        ok=buffer && offset<=f.vn->size && len<=f.vn->size-offset;
        uint64_t done=0,started=rdtsc_val();
        if (ok) f.offset=offset;
        while (ok && done<len) {
            uint64_t chunk=len-done; if (chunk>65536) chunk=65536;
            if (vfs_read(&f,(uint8_t*)buffer+done,chunk)!=chunk || rdtsc_val()-started>_usb_tsc_hz()*15) ok=false;
            else done+=chunk;
            wm_resource_checkpoint();
        }
    }
    vfs_close(&f); return ok;
}
static int wm_resource_list(const char* path, uint64_t index, char* name, bool* directory) {
    wm_resource_checkpoint();
    uint64_t size=0; VnodeType type=VnodeType::FILE;
    int result=vfs_readdir(path,index,name,&size,&type);
    *directory=type==VnodeType::DIRECTORY; return result;
}

// ── RDTSC Helper ─────────────────────────────────────────────────────────────
static inline uint64_t rdtsc_val() {
    uint64_t val;
    __asm__ volatile("rdtsc; shl $32, %%rdx; or %%rdx, %%rax" : "=a"(val) :: "rdx");
    return val;
}

// Kernel globals defined in kernel.cpp / scheduler.h
extern uint64_t g_last_frame_ticks;

extern uint32_t g_term_max_cols, g_term_max_rows;

struct WinRect {
    int32_t x1, y1, x2, y2;
    bool visible;
};

static uint64_t g_time_bg_ticks = 0;
static uint64_t g_time_win_ticks = 0;
static uint64_t g_time_rain_ticks = 0;
static uint64_t g_time_lock_ticks = 0;
static uint64_t g_time_vram_ticks = 0;
// Capacity (chars) of the top-right HUD line. The compositor thread dirties a region this wide once a second,
// so EVERY part of the line is flipped to the screen, not just its right-hand end.
#define HUD_MSG_CAP 260
static bool g_hud_sample_due=true;
static uint64_t g_client_render_ticks = 0; // time the rainbow CLIENT spent drawing its own surface (outside the compositor)
// Snapshot of the PREVIOUS frame's complete timings, taken at the end of wm_compose_dirty().
// The HUD is built in the middle of a frame, so it must read these, not the live counters
// (which are reset at frame start and only filled in after the HUD has been drawn).
static uint64_t g_snap_bg = 0, g_snap_win = 0, g_snap_rain = 0, g_snap_lock = 0, g_snap_vram = 0;

// HUD helper: append a TSC-tick duration as milliseconds with one decimal ("1.9").
static char* hud_put_ms1(char* sp, uint64_t ticks) {
    uint64_t t10 = tsc_hz ? (ticks * 10000ULL / tsc_hz) : 0;   // tenths of a millisecond
    char tmp[24]; to_str(t10 / 10, tmp);
    for (char* q = tmp; *q; ) *sp++ = *q++;
    *sp++ = '.'; *sp++ = (char)('0' + (t10 % 10));
    return sp;
}

static uint32_t wm_hid_modifiers(uint8_t bits) {
    return ((bits&0x11)?WIN_MOD_CTRL:0)|((bits&0x22)?WIN_MOD_SHIFT:0)|
           ((bits&0x44)?WIN_MOD_ALT:0)|((bits&0x88)?WIN_MOD_GUI:0);
}
#define WIN_KEY_HOME   0x1100u
#define WIN_KEY_END    0x1101u
#define WIN_KEY_DELETE 0x1102u
#define WIN_ROLE_APP 0u
#define WIN_ROLE_FILE_DIALOG 1u

#define WIN_EVENT_NONE         0u
#define WIN_EVENT_MOUSE_DOWN   1u
#define WIN_EVENT_MOUSE_UP     2u
#define WIN_EVENT_MOUSE_MOVE   3u
#define WIN_EVENT_MOUSE_SCROLL 4u
#define WIN_EVENT_KEY_DOWN     5u
#define WIN_EVENT_KEY_UP       6u
#define WIN_EVENT_CLOSE        7u
#define WIN_EVENT_RESIZE       8u

struct WinEvent {
    uint32_t type;    // WIN_EVENT_*
    int32_t  x;       // client-relative x
    int32_t  y;       // client-relative y
    uint32_t key;     // ASCII or scancode / button (1=L, 2=R, 4=M)
    uint32_t mods;    // WIN_MOD_*
    int32_t  delta;   // native wheel: positive up, negative down
};

#define WIN_EVENT_QUEUE_SIZE 64

static uint64_t g_surface_publication=0;
static uint64_t g_compositor_frame = 1;
struct Window {
    int id;
    char title[64];
    char executable[256];
    int32_t x, y, w, h;
    uint32_t* buffer;
    uint32_t buffer_pitch;
    PublishedPixels published[2];
    unsigned published_slot;
    uint64_t gpu_video_frames;
    uint64_t buffer_phys;   // physical base address of surface
    uint64_t buffer_pages;  // number of 4K pages
    uint64_t user_va;       // virtual address mapped into user space
    pid_t    owner_pid;     // task PID that owns this window
    bool visible;
    bool closable;
    bool chrome_drawn;
    bool is_system; // If true, handled specially (e.g. Terminal, Rain)
    bool close_pending; // separate from the bounded input queue: cannot be dropped
    int type;      // For system windows
    bool ghost_dragging;
    bool restore_drag_pending;
    int32_t ghost_x, ghost_y;
    int32_t drag_off_x, drag_off_y;



    // Per-window event queue
    WinEvent event_queue[WIN_EVENT_QUEUE_SIZE];
    uint32_t event_head;
    uint32_t event_tail;
    int32_t canvas_width,canvas_height,min_w,min_h;
    bool native_resize,resize_pending;
    bool premultiplied; // owner opt-in; legacy client alpha is ignored
    bool shadow_enabled;
    unsigned resize_edges;
    int32_t ghost_w,ghost_h,resize_mouse_x,resize_mouse_y;
    ResizeRect resize_original;
    Window* retired_next;
    bool minimized,maximized;
    unsigned workspace,snap_side;
    ResizeRect snap_restore;
    ResizeRect restore_rect;
    uint32_t role; // Semantic window role; ownership/executable remain those of the caller.
    struct TitleBarCache* titlebar_cache;
    PublishedFrame frame_publication;
    bool backdrop_blur;
    bool fullscreen,fullscreen_was_maximized,fullscreen_hide_cursor;
    bool snip_overlay;
    ResizeRect fullscreen_restore;
#if GPU_FRAME_DIAGNOSTICS
    enum class SizeAction : uint8_t { Initial,Edge,Button,DoubleClick,RestoreDrag };
    SizeAction last_size_action;
#endif
};
static const PublishedPixels& wm_frame_publication(Window* win){
    TtyIrqGuard guard;
    return win->frame_publication.sample(g_compositor_frame,win->published[win->published_slot]);
}

#define USER_WIN_BASE   0x0000600000000000ULL
#define USER_WIN_STRIDE 0x0000000010000000ULL // 256 MiB per window ID

#define MAX_WINDOWS 32
static Window* g_window_list[MAX_WINDOWS];
static Window* wm_find_window(int id);
static int     g_window_order[MAX_WINDOWS];
static int     g_window_count = 0;
static constexpr unsigned WM_DESKTOP_LIMIT=99;
static unsigned g_workspace_count=1;
static unsigned g_desktop_workspace=0,g_alt_tab_count=0;
static int g_alt_tab_ids[MAX_WINDOWS]{},g_alt_tab_index=-1;
static bool wm_workspace_member(const Window* win){
    return win&&win->visible&&win->workspace==g_desktop_workspace;
}
static bool wm_window_shown(const Window* win){
    return wm_workspace_member(win)&&!win->minimized;
}
static Window* g_win_terminal = nullptr;
static Window* g_win_log = nullptr;
static Window* g_win_test = nullptr;
static Window* g_win_rain = nullptr;

static int      g_focused_win_id = -1;
static int g_relative_win_id=-1;
static int64_t g_relative_x=0,g_relative_y=0;
static uint32_t g_kbd_modifiers = 0;

static inline bool wm_win_push_event(Window* win, const WinEvent& ev) {
    if (!win) return false;
    TtyIrqGuard guard;
    uint32_t next_head = (win->event_head + 1) % WIN_EVENT_QUEUE_SIZE;
    if (next_head == win->event_tail) {
        win->event_tail = (win->event_tail + 1) % WIN_EVENT_QUEUE_SIZE;
    }
    win->event_queue[win->event_head] = ev;
    win->event_head = next_head;
    task_wake_console(win->owner_pid);
    return true;
}

static inline bool wm_win_pop_event(Window* win, WinEvent* out_ev) {
    if (!win || !out_ev) return false;
    TtyIrqGuard guard;
    if (win->close_pending) {
        win->close_pending = false;
        *out_ev = {};
        out_ev->type = WIN_EVENT_CLOSE;
        return true;
    }
    if(win->resize_pending){win->resize_pending=false;*out_ev={};out_ev->type=WIN_EVENT_RESIZE;
        out_ev->x=win->w;out_ev->y=win->h;return true;}
    if (win->event_head == win->event_tail) return false;
    *out_ev = win->event_queue[win->event_tail];
    win->event_tail = (win->event_tail + 1) % WIN_EVENT_QUEUE_SIZE;
    return true;
}

// Pointer events use the old canvas coordinates. Keep keyboard input when
// changing the canvas, but discard pointer events that no longer match it.
static inline void wm_discard_pointer_events(Window* win) {
    TtyIrqGuard guard;
    uint32_t write=win->event_tail;
    for(uint32_t read=win->event_tail;read!=win->event_head;read=(read+1)%WIN_EVENT_QUEUE_SIZE){
        const WinEvent ev=win->event_queue[read];
        if(ev.type==WIN_EVENT_KEY_DOWN||ev.type==WIN_EVENT_KEY_UP){
            win->event_queue[write]=ev;write=(write+1)%WIN_EVENT_QUEUE_SIZE;
        }
    }
    win->event_head=write;
}

static uint32_t g_title_h = 28;
static uint32_t g_border  = 2;
static uint32_t g_pad     = 2;
#define CURSOR_W    12
#define CURSOR_H    19

#define WIN_TYPE_TERM 0
#define WIN_TYPE_TEST 1
#define WIN_TYPE_RAIN 2
#define WIN_TYPE_LOG  3
#define WIN_TYPE_USER 10

// ─── Window surfaces: damage API ────────────────────────────────────────────
// A client draws into win->buffer (its SURFACE, origin = top-left of the client area), then calls
// wm_surface_damage*() with the rectangle that changed. The compositor never needs to know what
// the client is: damage is converted to a screen dirty-rect and every window is composed the same way.
static inline void wm_surface_damage(Window* win, int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    if (!win || !win->visible || !fb) return;
    if(win->canvas_width&&win->canvas_height&&(win->canvas_width!=win->w||win->canvas_height!=win->h)){
        x1=(int64_t)x1*win->w/win->canvas_width;y1=(int64_t)y1*win->h/win->canvas_height;
        x2=((int64_t)x2*win->w+win->canvas_width-1)/win->canvas_width;
        y2=((int64_t)y2*win->h+win->canvas_height-1)/win->canvas_height;
    }
    int32_t sx1, sy1, sx2, sy2;
    if (!surface_damage_to_screen(win->x, win->y, win->w, win->h, x1, y1, x2, y2,
                                  (int32_t)fb->width, (int32_t)fb->height, &sx1, &sy1, &sx2, &sy2)) return;
    uint32_t ux1 = (uint32_t)sx1, ux2 = (uint32_t)sx2 - 1;
    uint32_t uy1 = (uint32_t)sy1, uy2 = (uint32_t)sy2 - 1;
    wm_dirty_add(ux1, ux2, uy1, uy2);
    g_needs_refresh = true;
}
static inline void wm_damage_window_full(Window* win) {
    if (!win || !win->visible || !fb) return;
    int32_t x1 = win->x;
    int32_t y1 = win->y - (int32_t)g_title_h;
    int32_t x2 = win->x + win->w;
    int32_t y2 = win->y + win->h;
    if(win->shadow_enabled&&!win->maximized){
        auto r=window_shadow_bounds({x1,y1,x2,y2});
        x1=r.x1;y1=r.y1;x2=r.x2;y2=r.y2;
    }
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 > (int32_t)fb->width) x2 = (int32_t)fb->width;
    if (y2 > (int32_t)fb->height) y2 = (int32_t)fb->height;
    if (x2 > x1 && y2 > y1) {
        wm_dirty_add((uint32_t)x1, (uint32_t)(x2 - 1), (uint32_t)y1, (uint32_t)(y2 - 1));
        g_needs_refresh = true;
    }
}

static void wm_damage_window_title(const Window* win) {
    if(!fb||!win||!wm_window_shown(win))return;
    const auto title=visibility_clip(win->x,win->y,win->w,0,g_title_h,fb->width,fb->height);
    if(visibility_valid(title))wm_dirty_add(title.x1,title.x2-1,title.y1,title.y2-1);
}

// Call with interrupts disabled while examining the live window stack.
static bool wm_desktop_stats_visible() {
    for(int i=0;i<g_window_count;++i){
        const auto* win=g_window_list[i];
        if(win&&wm_window_shown(win)&&win->maximized)return false;
    }
    return true;
}

static inline void wm_surface_damage_all(Window* win) {
    if (!win) return;
    if (!win->chrome_drawn) {
        wm_damage_window_full(win);
        win->chrome_drawn = true;
    } else {
        wm_surface_damage(win, 0, 0, win->w, win->h);
    }
}

static uint32_t test_w, test_h;
static uint32_t rain_w, rain_h;
static uint32_t rain_scroll = 0;
static uint32_t g_rainbow_lut[360];
static uint32_t g_rainbow_wide[720]; // wide[j] = lut[j/2]: one entry per PIXEL, so a row is a plain cyclic window
static uint32_t wm_win_x, wm_win_y, wm_win_w, wm_win_h;
static uint32_t g_taskbar_h = 40; // Default, will be recalculated in wm_init
static uint32_t g_sb_w = 92;
static uint32_t g_wbtn_w = 124;
static StartButtonStyle g_start_style = START_BLUE;
static TaskbarStyle g_taskbar_style=TASKBAR_SOFT;

static void wm_set_start_style(StartButtonStyle style) {
    g_start_style=style;
    uint32_t wide=fb->height*138/1080;
    g_sb_w=style==START_ICON_ONLY ? g_taskbar_h-10 : wide<80 ? 80 : wide;
    wm_dirty_add(0,fb->width-1,fb->height-g_taskbar_h,fb->height-1);
    g_needs_refresh=true;
}

static void wm_load_taskbar_style(){
    file config{};char bytes[2];
    if(vfs_open(taskbar_style_path,0,&config)!=0)return;
    uint64_t size=config.vn->size;
    if(size&&size<=sizeof(bytes)&&vfs_read(&config,bytes,size)==size)
        g_taskbar_style=taskbar_style_parse(bytes,(unsigned)size);
    vfs_close(&config);
}

static void wm_load_start_style() {
    char bytes[2];
    file config{};
    if (vfs_open(start_style_path,0,&config)!=0) return;
    uint64_t size=config.vn->size;
    if (size && size<=sizeof(bytes) && vfs_read(&config,bytes,size)==size)
        wm_set_start_style(start_style_parse(bytes,(unsigned)size));
    vfs_close(&config);
}

static VisibleRect wm_start_button_rect() {
    constexpr int left=6, inset=5;
    return {left,(int)fb->height-(int)g_taskbar_h+inset,
            left+(int)g_sb_w,(int)fb->height-inset};
}

static bool wm_start_button_hit(int x,int y) {
    if (!fb || wm_fullscreen_active()) return false;
    auto button=wm_start_button_rect();
    return x>=button.x1 && x<button.x2 && y>=button.y1 && y<button.y2;
}

static void wm_start_button_damage() {
    if (!fb) return;
    auto button=wm_start_button_rect();
    if (!visibility_valid(button)) return;
    wm_dirty_add(button.x1,button.x2-1,button.y1,button.y2-1);
    g_needs_refresh=true;
}

// ── Start Menu (taskbar popup) ────────────────────────────────
#define g_menu_app_count ((int)g_resources_catalog->count)
static bool  g_menu_open = false;
static int g_menu_first = 0;
static bool g_menu_all_apps=false;
static int g_menu_selected=0,g_menu_recent_selected=0;
static constexpr int MENU_RECENT_LIMIT=6;
static char g_menu_recent_paths[MENU_RECENT_LIMIT][256]{};
static int g_menu_recent_count=0;
static uint64_t g_menu_recent_revision=0;
static char g_menu_query[resources::menu_query_size]{};
static int g_menu_matches = 0;
static uint64_t g_menu_query_revision = 0;
static CaretBlink<uint64_t> g_menu_caret;
static bool g_menu_caret_visible = false;
// Shell popups are mutually exclusive and share one WB surface.
struct MenuPixelCache {
    uint8_t* pixels=nullptr;
    uint64_t capacity=0,key=0,popup_key=0,layout=0;
    int hover=-1;
    bool caret=false;
};
static MenuPixelCache g_menu_pixel_cache{};
static void wm_prepare_menu_cache(){
    uint64_t bytes=(uint64_t)fb->pitch*fb->height;
    if(bytes>64*1024*1024 || g_menu_pixel_cache.capacity>=bytes)return;
    auto* pixels=(uint8_t*)kmalloc(bytes);
    if(!pixels)return;
    kfree(g_menu_pixel_cache.pixels);
    g_menu_pixel_cache={pixels,bytes,0};
}
static void wm_taskbar_close();
static bool wm_taskbar_popup_open();
static bool wm_taskbar_escape(char c,uint32_t mods);
// Action IDs never overlap catalog indices.
static constexpr int MENU_RESTART = -2, MENU_SHUTDOWN = -3;
static constexpr int MENU_PREVIOUS = -4, MENU_NEXT = -5;
static constexpr int MENU_SLEEP = -6, MENU_POWER = -7, MENU_POWER_DISMISS = -8;
static constexpr int MENU_SETTINGS = -9;
static constexpr int MENU_ALL_APPS=-10,MENU_APPS_FOCUS=-11,MENU_RECENT_FOCUS=-12,MENU_SEARCH=-13;
static constexpr int MENU_RECENT_BASE=-32; // subtract visible recent slot

static constexpr int menu_power_actions[]={MENU_SLEEP,MENU_SHUTDOWN,MENU_RESTART};
static bool g_menu_power_open=false, g_sleep_available=false;
enum class SleepBlock : uint8_t { Firmware, NeedsS3, MultipleCpus, Graphics, Registers, WakeFailed, None,
                                  S3Platform, S3Usb, S3Disk, S3Display, S3Renderer };
static SleepBlock g_sleep_block=SleepBlock::Firmware;
static const char* wm_sleep_block_label(SleepBlock block){
    switch(block){
        case SleepBlock::NeedsS3: return "Needs S3 support";
        case SleepBlock::MultipleCpus: return "Multiple CPUs active";
        case SleepBlock::Graphics: return "GPU acceleration active";
        case SleepBlock::Registers: return "Firmware incompatible";
        case SleepBlock::WakeFailed: return "Wake check failed";
        case SleepBlock::S3Platform: return "S3 platform check";
        case SleepBlock::S3Usb: return "USB controller";
        case SleepBlock::S3Disk: return "USB system disk";
        case SleepBlock::S3Display: return "Display mapping";
        case SleepBlock::S3Renderer: return "Renderer not ready";
        default: return "Unavailable";
    }
}
static int g_menu_footer_focus=-1;
static int g_menu_power_selected=-1;
static inline int32_t wm_menu_scale(int32_t value, int32_t minimum) {
    int32_t scaled = (int32_t)(fb->height * value / 1080);
    return scaled < minimum ? minimum : scaled;
}
static StartPanelLayout wm_start_panel(){
    int scale=fb->height>=2160?200:fb->height>=1440?150:100;
    return start_panel_layout(fb->width,fb->height,g_taskbar_h,scale);
}
static inline int32_t wm_menu_pad() { return wm_start_panel().px(18); }
static VisibleRect start_visible(FlyoutRect r){return {r.x,r.y,r.x+r.w,r.y+r.h};}
static VisibleRect wm_power_button(int x,int y,int w,int h){
    (void)x;(void)y;(void)w;(void)h;return start_visible(wm_start_panel().power());
}
static VisibleRect wm_settings_button(int x,int y,int w,int h){
    (void)x;(void)y;(void)w;(void)h;return start_visible(wm_start_panel().settings());
}
static int wm_power_row_height(){return wm_menu_scale(40,32);}
static VisibleRect wm_power_panel(VisibleRect button,int menu_width,SleepBlock block);
static bool wm_power_contains(VisibleRect r,int x,int y){return x>=r.x1&&x<r.x2&&y>=r.y1&&y<r.y2;}

static inline void wm_menu_geom(int32_t* px,int32_t* py,int32_t* pw,int32_t* ph){
    auto r=wm_start_panel().panel;*px=r.x;*py=r.y;*pw=r.w;*ph=r.h;
}
static bool wm_menu_home(){return !g_menu_all_apps&&!*g_menu_query;}
static StartMenuList wm_menu_list(){
    auto l=wm_start_panel();
    return {wm_menu_home()?resources::start_home_count(g_resources_catalog):
        *g_menu_query?g_menu_matches:g_menu_app_count,
        wm_menu_home()?l.grid_capacity():l.list_rows,g_menu_first};
}
static void wm_menu_count_matches(){
    g_menu_matches=0;
    if(!*g_menu_query)return;
    for(int i=0;i<g_menu_app_count;++i)
        if(resources::menu_matches(g_resources_catalog->apps[i].app,g_menu_query))++g_menu_matches;
}
static int wm_menu_catalog_index(int result,const char* query){
    return wm_menu_home()?resources::start_home_index(g_resources_catalog,result):
        resources::start_list_index(g_resources_catalog,result,query,true);
}
static int wm_menu_recent_index(int slot){
    if(slot<0||slot>=2)return -1;
    for(int recent=0;recent<g_menu_recent_count;++recent){
        for(int i=0;i<g_menu_app_count;++i){
            if(resources::equal(g_resources_catalog->apps[i].app.exec,g_menu_recent_paths[recent])&&
               g_resources_catalog->apps[i].app.available){
                if(slot--==0)return i;break;
            }
        }
    }
    return -1;
}
static int wm_menu_recent_visible(){
    return wm_menu_recent_index(1)>=0?2:wm_menu_recent_index(0)>=0?1:0;
}
static inline void wm_menu_dirty_rect();
static void wm_menu_note_launch(const char* path){
    if(!path||!path[0]||resources::length(path)>=256)return;
    TtyIrqGuard guard;
    int previous=-1;
    for(int i=0;i<g_menu_recent_count;++i)if(resources::equal(path,g_menu_recent_paths[i])){previous=i;break;}
    if(previous==0)return;
    int end=previous>=0?previous:g_menu_recent_count<MENU_RECENT_LIMIT?g_menu_recent_count++:MENU_RECENT_LIMIT-1;
    for(int i=end;i>0;--i)resources::copy(g_menu_recent_paths[i],256,g_menu_recent_paths[i-1]);
    resources::copy(g_menu_recent_paths[0],256,path);++g_menu_recent_revision;
    if(g_menu_open&&wm_menu_home()){++g_resource_demand_generation;g_resources_requested=true;wm_menu_dirty_rect();}
}
static inline int wm_menu_hit_test(int32_t mx,int32_t my,bool* in_panel=nullptr){
    if(!g_menu_open||!fb){if(in_panel)*in_panel=false;return -1;}
    auto l=wm_start_panel();auto r=l.panel;bool inside=r.contains(mx,my);
    if(in_panel)*in_panel=inside;if(!inside)return -1;
    auto power=start_visible(l.power());
    if(l.power().contains(mx,my))return MENU_POWER;
    if(l.settings().contains(mx,my))return MENU_SETTINGS;
    if(g_menu_power_open){
        auto panel=wm_power_panel(power,r.w,g_sleep_available?SleepBlock::None:g_sleep_block);
        if(!wm_power_contains(panel,mx,my))return MENU_POWER_DISMISS;
        int offset=my-panel.y1-6;
        if(offset>=0&&offset<3*wm_power_row_height())return menu_power_actions[offset/wm_power_row_height()];
        return -1;
    }
    if(l.search().contains(mx,my))return MENU_SEARCH;
    if(l.switch_view().contains(mx,my))return MENU_ALL_APPS;
    auto list=wm_menu_list();
    if(l.page(-1).contains(mx,my)&&list.clamped()>0)return MENU_PREVIOUS;
    if(l.page(1).contains(mx,my)&&list.clamped()<list.limit())return MENU_NEXT;
    for(int i=0;i<list.rows;++i){
        auto cell=wm_menu_home()?l.grid(i):l.list(i);
        if(cell.contains(mx,my))return wm_menu_catalog_index(list.item(i),g_menu_query);
    }
    if(wm_menu_home())for(int i=0;i<wm_menu_recent_visible();++i)
        if(l.recent(i).contains(mx,my))return MENU_RECENT_BASE-i;
    return -1;
}

// Rebuild the app list: /apps registrations, then /bin and /home/Applications (.wiz and .elf), excluding the shell.

static inline void wm_menu_refresh() {
    g_resources_refresh = true;
    ++g_resource_demand_generation;
    g_resources_requested = true;
}

// Mark the whole panel dirty so the compositor repaints it.
static inline void wm_menu_dirty_rect() {
    if (!fb) return;
    int32_t px, py, pw, ph;
    wm_menu_geom(&px, &py, &pw, &ph);
    uint32_t x1 = (uint32_t)(px > 0 ? px : 0), y1 = (uint32_t)(py > 0 ? py : 0);
    int32_t xe = px + pw - 1; // panel right edge, inclusive
    int32_t ye = py + ph - 1; // panel bottom edge, inclusive
    uint32_t x2 = (xe < (int32_t)fb->width)  ? (uint32_t)xe : fb->width - 1;
    uint32_t y2 = (ye < (int32_t)fb->height) ? (uint32_t)ye : fb->height - 1;
    wm_dirty_add(x1, x2, y1, y2);
    g_needs_refresh = true;
}

static void wm_menu_scroll(int delta){
    if(!g_menu_open||!fb||g_menu_power_open)return;
    auto list=wm_menu_list();int next=list.scrolled(delta);
    if(next==list.clamped())return;
    g_menu_first=next;
    if(g_menu_selected<next||g_menu_selected>=next+list.rows)g_menu_selected=next;
    g_resources_requested=true;wm_menu_dirty_rect();
}
static void wm_menu_select(int result){
    auto list=wm_menu_list();if(list.count<=0)return;
    if(result<0)result=0;if(result>=list.count)result=list.count-1;
    g_menu_footer_focus=MENU_APPS_FOCUS;g_menu_selected=result;
    if(result<list.clamped()){g_menu_first=result;g_resources_requested=true;}
    else if(result>=list.clamped()+list.rows){
        g_menu_first=result-list.rows+1;
        if(wm_menu_home())g_menu_first=(result/list.rows)*list.rows;
        list.first=g_menu_first;g_menu_first=list.clamped();g_resources_requested=true;
    }
    wm_menu_dirty_rect();
}
static void wm_menu_show_power(bool show,bool keyboard=false){
    g_menu_power_open=show;
    g_menu_footer_focus=keyboard?MENU_POWER:-1;
    g_menu_power_selected=show&&keyboard ? (g_sleep_available?0:1) : -1;
    wm_menu_dirty_rect();
}

static void wm_menu_reset_caret() {
    g_menu_caret.reset(g_tick_count);
    g_menu_caret_visible=true;
}

static void wm_menu_caret_tick() {
    if (!g_menu_open || g_menu_power_open || g_menu_footer_focus!=-1) return;
    TtyIrqGuard guard;
    if (!g_menu_open) return;
    bool visible=g_menu_caret.visible(g_tick_count);
    if (visible==g_menu_caret_visible) return;
    g_menu_caret_visible=visible;

    auto r=wm_start_panel().search();
    wm_dirty_add(r.x,r.x+r.w-1,r.y,r.y+r.h-1);
    g_needs_refresh=true;
}

static void wm_menu_query_changed() {
    wm_menu_reset_caret();
    g_menu_first=0;g_menu_selected=0;g_menu_footer_focus=-1;
    wm_menu_count_matches();
    ++g_menu_query_revision;
    ++g_resource_demand_generation;
    g_resources_requested=true;
    wm_menu_dirty_rect();
}

static void wm_menu_focus_search(){g_menu_footer_focus=-1;wm_menu_reset_caret();wm_menu_dirty_rect();}
static void wm_menu_toggle_view(){
    if(*g_menu_query){*g_menu_query=0;wm_menu_query_changed();return;}
    g_menu_all_apps=!g_menu_all_apps;
    wm_menu_query_changed();
    if(wm_menu_list().count)wm_menu_select(0);
}
static inline void wm_menu_open() {
    gpu_menu_begin();
    wm_taskbar_close();
    g_menu_open = true;
    g_menu_power_open=false;
    g_menu_footer_focus=-1;
    g_menu_power_selected=-1;
    wm_menu_reset_caret();
    g_menu_all_apps=false;g_menu_first=0;g_menu_selected=0;g_menu_recent_selected=0;
    if (*g_menu_query) {
        *g_menu_query=0;
        ++g_menu_query_revision;
    }
    ++g_resource_demand_generation;g_resources_requested=true;
    // Rapid reopenings reuse the complete snapshot. Refresh at the next open
    // after five seconds, preserving discovery of externally replaced assets.
    uint64_t now=rdtsc_val();
    const bool refresh=!g_resource_refresh_ticks||!tsc_hz||now-g_resource_refresh_ticks>=tsc_hz*5;
#if GPU_FRAME_DIAGNOSTICS
    GpuGapScope opening(GpuGapActivity::StartOpen,refresh?"refresh":"cached");
#endif
    if(auto* trace=gpu_menu_open_trace()){
        trace->requested=now;
        trace->refresh=refresh;
    }
    if (refresh)
        wm_menu_refresh();
    // Menu icons are already part of the resident catalog demand.
    wm_start_button_damage();
    wm_menu_dirty_rect();
}

static inline void wm_menu_close() {
    if (!g_menu_open) return;
#if GPU_FRAME_DIAGNOSTICS
    GpuGapScope closing(GpuGapActivity::StartClose);
#endif
    g_menu_open = false;
    g_menu_power_open=false;
    g_menu_footer_focus=-1;
    wm_start_button_damage();
    wm_menu_dirty_rect(); // geometry unchanged: the list stays cached until next open
}

static bool wm_menu_item_rect(int item,FlyoutRect& r){
    auto l=wm_start_panel();auto list=wm_menu_list();
    if(item<=MENU_RECENT_BASE&&item>MENU_RECENT_BASE-2&&wm_menu_home()){
        r=l.recent(MENU_RECENT_BASE-item);return true;
    }
    if(item>=0)for(int i=0;i<list.rows;++i){
        if(wm_menu_catalog_index(list.item(i),g_menu_query)==item){r=wm_menu_home()?l.grid(i):l.list(i);return true;}
    }
    return false;
}
static inline void wm_menu_hover_dirty(int previous,int current){
    if(previous==current||!g_menu_open)return;
    if(g_menu_power_open){wm_menu_dirty_rect();return;}
    auto whole=wm_start_panel().panel;
    int hits[]={previous,current};for(int hit:hits){
        if(hit==-1)continue;
        FlyoutRect r{};if(!wm_menu_item_rect(hit,r)){wm_menu_dirty_rect();return;}
        wm_dirty_add(whole.x,whole.x+whole.w-1,r.y,r.y+r.h-1);
    }
    g_needs_refresh=true;
}

static TextClipboard g_text_clipboard;
static bool g_clipboard_open=false;
static uint64_t g_clipboard_popup_revision=1;
static uint64_t g_clipboard_popup_renders=0,g_clipboard_popup_reuses=0;
static int g_clipboard_selected=0,g_clipboard_first=0,g_clipboard_target=-1;
static constexpr int CLIPBOARD_HEADER=44,CLIPBOARD_ROW=68,CLIPBOARD_FOOTER=32,
    CLIPBOARD_PAD=10,CLIPBOARD_GAP=6,CLIPBOARD_VISIBLE_ROWS=4,
    CLIPBOARD_CLEAR_WIDTH=128,CLIPBOARD_ACTION_WIDTH=32,CLIPBOARD_ACTION_HEIGHT=23,
    CLIPBOARD_PIN_TOP=6,CLIPBOARD_DELETE_TOP=33;
struct ClipboardPanel {
    int x,y,w,h,rows;
    bool scrollable;
    int list_top()const{return y+CLIPBOARD_HEADER+CLIPBOARD_PAD;}
    int card_right()const{return x+w-CLIPBOARD_PAD-(scrollable?8:0);}
    int action_left()const{return card_right()-8-CLIPBOARD_ACTION_WIDTH;}
    int clear_left()const{return x+w-6-CLIPBOARD_CLEAR_WIDTH;}
};
static ClipboardPanel wm_clipboard_panel(){
    int w=(int)fb->width-16;if(w>400)w=400;
    int available=(int)fb->height-(int)g_taskbar_h-16-CLIPBOARD_HEADER-CLIPBOARD_FOOTER-2*CLIPBOARD_PAD;
    int rows=available/CLIPBOARD_ROW;
    int count=g_text_clipboard.history_size();
    if(rows>count)rows=count;
    if(rows<1)rows=1;
    if(rows>CLIPBOARD_VISIBLE_ROWS)rows=CLIPBOARD_VISIBLE_ROWS;
    int h=CLIPBOARD_HEADER+2*CLIPBOARD_PAD+rows*CLIPBOARD_ROW+(count?CLIPBOARD_FOOTER:0);
    return {(int)fb->width-w-8,(int)fb->height-(int)g_taskbar_h-h-8,w,h,rows,count>rows};
}
static void wm_clipboard_damage(){
    ++g_clipboard_popup_revision;
    if(!fb||!g_clipboard_open)return;
    auto p=wm_clipboard_panel();
    wm_dirty_add(p.x,p.x+p.w-1,p.y,p.y+p.h-1);
    g_needs_refresh=true;
}
static void wm_clipboard_close(){
    wm_clipboard_damage();
    g_clipboard_open=false;
}
static void wm_task_switch_modifiers(WinKeyTap& tap,uint32_t mods);
static void wm_gui_key_update(WinKeyTap& tap,uint32_t mods,bool other_key_held){
    wm_task_switch_modifiers(tap,mods);
    if(!tap.update(mods,other_key_held)||!fb)return;
    TtyIrqGuard guard;
    if(g_menu_open)wm_menu_close();
    else {wm_clipboard_close();wm_menu_open();}
}
static void wm_clipboard_paste(int target);
static void wm_clipboard_accept(unsigned index){
    if(!g_text_clipboard.select(index))return;
    wm_clipboard_close();
    wm_clipboard_paste(g_clipboard_target);
}
enum class ClipboardAction { Paste, Pin, Delete };
struct ClipboardHit {
    int index=-1;
    ClipboardAction action=ClipboardAction::Paste;
    bool operator==(const ClipboardHit&)const=default;
};
static ClipboardHit wm_clipboard_hit(int x,int y){
    if(!g_clipboard_open)return {};
    auto p=wm_clipboard_panel();
    int offset=y-p.list_top();
    if(x<p.x+CLIPBOARD_PAD||x>=p.card_right()||offset<0||offset>=p.rows*CLIPBOARD_ROW||
        offset%CLIPBOARD_ROW>=CLIPBOARD_ROW-CLIPBOARD_GAP)return {};
    int index=g_clipboard_first+offset/CLIPBOARD_ROW;
    if(index>=(int)g_text_clipboard.history_size())return {};
    if(x>=p.action_left()&&x<p.action_left()+CLIPBOARD_ACTION_WIDTH){
        int y=offset%CLIPBOARD_ROW;
        if(y>=CLIPBOARD_PIN_TOP&&y<CLIPBOARD_PIN_TOP+CLIPBOARD_ACTION_HEIGHT)return {index,ClipboardAction::Pin};
        if(y>=CLIPBOARD_DELETE_TOP&&y<CLIPBOARD_DELETE_TOP+CLIPBOARD_ACTION_HEIGHT)return {index,ClipboardAction::Delete};
    }
    return {index,ClipboardAction::Paste};
}
static void wm_clipboard_move(int delta){
    TtyIrqGuard guard;
    int last=(int)g_text_clipboard.history_size()-1;
    if(last<0){g_clipboard_first=g_clipboard_selected=0;wm_clipboard_damage();return;}
    auto p=wm_clipboard_panel();
    g_clipboard_selected+=delta;
    if(g_clipboard_selected<0)g_clipboard_selected=0;
    if(g_clipboard_selected>last)g_clipboard_selected=last;
    int last_page=last-p.rows+1;
    if(last_page<0)last_page=0;
    if(g_clipboard_first>last_page)g_clipboard_first=last_page;
    if(g_clipboard_selected<g_clipboard_first)g_clipboard_first=g_clipboard_selected;
    if(g_clipboard_selected>=g_clipboard_first+p.rows)g_clipboard_first=g_clipboard_selected-p.rows+1;
    wm_clipboard_damage();
}
static void wm_clipboard_scroll(int delta){
    TtyIrqGuard guard;
    auto p=wm_clipboard_panel();
    if(!p.scrollable)return;
    int last=(int)g_text_clipboard.history_size()-p.rows;
    int first=g_clipboard_first+delta;
    if(first<0)first=0;
    if(first>last)first=last;
    if(first==g_clipboard_first)return;
    g_clipboard_first=first;
    if(g_clipboard_selected<first)g_clipboard_selected=first;
    if(g_clipboard_selected>=first+p.rows)g_clipboard_selected=first+p.rows-1;
    wm_clipboard_damage();
}
static void wm_clipboard_toggle_pin(unsigned index){
    if(g_text_clipboard.toggle_pin(index)){g_clipboard_selected=index;wm_clipboard_damage();}
}
static void wm_clipboard_delete(unsigned index){
    if(index>=g_text_clipboard.history_size())return;
    wm_clipboard_damage();
    g_text_clipboard.erase(index);
    g_clipboard_selected=index;
    wm_clipboard_move(0);
}
static bool wm_clipboard_click(int x,int y){
    if(!g_clipboard_open)return false;
    TtyIrqGuard guard;
    auto p=wm_clipboard_panel();
    if(x>=p.x&&x<p.x+p.w&&y>=p.y&&y<p.y+p.h){
        if(y>=p.y+6&&y<p.y+CLIPBOARD_HEADER-6&&x>=p.clear_left()&&x<p.x+p.w-6){
            wm_clipboard_damage();
            g_text_clipboard.clear_unpinned();g_clipboard_selected=g_clipboard_first=0;wm_clipboard_damage();
        }else{
            auto hit=wm_clipboard_hit(x,y);
            if(hit.index>=0){
                if(hit.action==ClipboardAction::Pin)wm_clipboard_toggle_pin(hit.index);
                else if(hit.action==ClipboardAction::Delete)wm_clipboard_delete(hit.index);
                else wm_clipboard_accept(hit.index);
            }
        }
    }else wm_clipboard_close();
    return true;
}
static bool wm_clipboard_key(char c,uint32_t key,uint32_t mods,bool repeat){
    if(!g_clipboard_open&&!((c=='v'||c=='V')&&mods==WIN_MOD_GUI))return false;
    TtyIrqGuard guard;
    if((c=='v'||c=='V')&&mods==WIN_MOD_GUI){
        if(!repeat&&fb&&fb->width>=236&&
            fb->height>=g_taskbar_h+16+CLIPBOARD_HEADER+2*CLIPBOARD_PAD+CLIPBOARD_ROW+CLIPBOARD_FOOTER){
            if(g_clipboard_open)wm_clipboard_close();
            else {
                wm_menu_close();wm_taskbar_close();g_clipboard_selected=g_clipboard_first=0;
                g_clipboard_target=g_focused_win_id;g_clipboard_open=true;wm_clipboard_damage();
            }
        }
        return true;
    }
    if(key==0x52)wm_clipboard_move(-1);
    else if(key==0x51)wm_clipboard_move(1);
    else if(c==27)wm_clipboard_close();
    else if(!repeat&&!(mods&~WIN_MOD_SHIFT)&&(c=='p'||c=='P'))wm_clipboard_toggle_pin(g_clipboard_selected);
    else if(!repeat&&!mods&&key==0x4c)wm_clipboard_delete(g_clipboard_selected);
    else if(!repeat&&(c=='\n'||c=='\r'))wm_clipboard_accept(g_clipboard_selected);
    return true;
}

static uint32_t wm_icon_size(uint32_t value, uint32_t minimum, uint32_t maximum) {
    return value<minimum ? minimum : value>maximum ? maximum : value;
}
static resources::Store g_resource_store{{wm_resource_read,wm_resource_list,wm_resource_range,wm_resource_checkpoint}};
static uint64_t wm_trace_cpu_cycles(){
    TtyIrqGuard guard;
    scheduler_account_cpu(rdtsc_val());
    return g_current_task?g_current_task->cpu_cycles:0;
}
static void wm_damage_catalog_ui(const resources::Catalog* previous);
static void wm_resources_reload() {
    auto* menu_trace=gpu_menu_open_trace();
    uint64_t resource_started=rdtsc_val();
    uint64_t trace_cpu=GPU_RCS_ALPHA?wm_trace_cpu_cycles():0;
    if(menu_trace){
        if(!menu_trace->resource_start)menu_trace->resource_start=resource_started;
    }
    auto start=wm_start_panel();
    resources::Demand demand{};
    uint64_t flags,generation;
    bool refresh;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    generation=g_resource_demand_generation;
    refresh=g_resources_refresh; g_resources_refresh=false;
    {
        auto list=wm_menu_list();
        demand.menu_rows=list.rows;demand.menu_home=wm_menu_home();demand.menu_sorted=!demand.menu_home;
        if(demand.menu_home)for(int i=0;i<2;++i){int at=wm_menu_recent_index(i);if(at>=0)
            resources::copy(demand.recent_exec[demand.recent_count++],256,g_resources_catalog->apps[at].app.exec);}
        // Warm the next page on the worker, including before the first scroll.
        demand.menu_ahead=list.rows;
        demand.menu_first=list.clamped();
        resources::copy(demand.menu_query,sizeof(demand.menu_query),g_menu_query);
    }
    for (int i=0;i<g_window_count;++i) {
        const Window* win=g_window_list[i];
        if (!win || !win->visible) continue;
        if (!win->is_system && win->role==WIN_ROLE_FILE_DIALOG) demand.system[resources::file_dialog_icon]=true;
        else if (win->is_system && win->type>=0 && win->type<4) demand.system[win->type]=true;
        else if (!win->is_system && demand.window_count<32) {
            resources::copy(demand.executables[demand.window_count++],256,win->executable);
            bool registered=false;
            for (unsigned k=0;k<g_resources_catalog->count;++k)
                if (resources::equal(win->executable,g_resources_catalog->apps[k].app.exec)) registered=true;
            for (unsigned k=0;k<g_resources_catalog->extra_count && k<resources::max_extra;++k)
                if (resources::equal(win->executable,g_resources_catalog->extra[k].app.exec)) registered=true;
            if (resources::equal(win->executable,"/share/system/console.elf"))demand.system[0]=true;
            else if (!registered) demand.system[4]=true;
        }
    }
    if (flags&(1u<<9)) __asm__ volatile("sti" ::: "memory");
    resources::Catalog* next;
    {
#if GPU_FRAME_DIAGNOSTICS
        GpuGapScope loading(GpuGapActivity::Resources,refresh?"rescan":"window icons");
#endif
        next=resources::build(g_resource_store,wm_icon_size(start.px(32),16,128),
                                wm_icon_size(g_title_h-8,12,64),wm_icon_size(g_taskbar_h-16,16,64),
                                demand,refresh ? nullptr : g_resources_catalog);
    }
    // An open request may arrive while the worker is already loading.
    if(!menu_trace)menu_trace=gpu_menu_open_trace();
    if(menu_trace){
        if(!menu_trace->resource_start)menu_trace->resource_start=resource_started;
        menu_trace->resource_done=rdtsc_val();
        menu_trace->resource_cpu+=wm_trace_cpu_cycles()-trace_cpu;
    }
    if (!next) { if (refresh) g_resources_refresh=true; return; }
    resources::Catalog* previous;
    // The compositor can be preempted halfway through a draw; never free its
    // snapshot or change the menu geometry until that read has finished.
    for (;;) {
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
        if (generation!=g_resource_demand_generation) {
            g_resources_requested=true;
            if (refresh) g_resources_refresh=true;
            if (flags&(1u<<9)) __asm__ volatile("sti" ::: "memory");
            resources::release(next); return;
        }
        if (!__atomic_load_n(&g_resource_readers,__ATOMIC_ACQUIRE)) {
            {
#if GPU_FRAME_DIAGNOSTICS
                GpuGapScope publishing(GpuGapActivity::CatalogPublish);
#endif
                if (g_menu_open) wm_menu_dirty_rect();
                previous=g_resources_catalog; g_resources_catalog=next;++g_decoration_epoch;
                wm_menu_count_matches();
                auto list=wm_menu_list();
                g_menu_first=list.clamped();
                if(g_menu_selected>=list.count)g_menu_selected=list.count?list.count-1:0;
                // Discovery can change the viewport size or clamp its first
                // row. Resolve those newly visible icons in the next snapshot.
                if(demand.menu_first!=(unsigned)g_menu_first || demand.menu_rows!=(unsigned)list.rows){
                    ++g_resource_demand_generation;g_resources_requested=true;
                }
                if(menu_trace)menu_trace->resource_commit=rdtsc_val();
                if (refresh) g_resource_refresh_ticks=rdtsc_val();
                wm_damage_catalog_ui(previous);
            }
            if (flags&(1u<<9)) __asm__ volatile("sti" ::: "memory");
            break;
        }
        if (flags&(1u<<9)) __asm__ volatile("sti" ::: "memory");
        task_sleep_ms(1);
    }
    if (previous!=&g_empty_catalog) resources::release(previous);
}
static void wm_resource_worker() {
    // Let the timer preempt catalog loading, including its disk reads.
    __asm__ volatile("sti" ::: "memory");
    for (;;) {
        if (g_resources_requested) {
            g_resources_requested=false;
            g_resource_cooperative=true;g_resource_slice_started=rdtsc_val();
            wm_resources_reload();
            g_resource_cooperative=false;
            if(g_resources_requested)continue;
        }
        task_sleep_ms(g_menu_open?10:50);
    }
}
static const resources::Icons& wm_window_icons(const Window* window,const resources::Catalog* catalog=g_resources_catalog) {
    if(!window->is_system&&window->role==WIN_ROLE_FILE_DIALOG)return catalog->system[resources::file_dialog_icon];
    if(resources::equal(window->executable,"/share/system/console.elf"))return catalog->system[0];
    if (window->is_system && window->type>=0 && window->type<4)
        return catalog->system[window->type];
    for (unsigned i=0;i<catalog->count;++i)
        if (resources::equal(window->executable,catalog->apps[i].app.exec))
            return catalog->apps[i].icons;
    for (unsigned i=0;i<catalog->extra_count && i<resources::max_extra;++i)
        if (resources::equal(window->executable,catalog->extra[i].app.exec))
            return catalog->extra[i].icons;
    return catalog->system[4];
}
static void wm_draw_icon(const Image& image, int32_t x, int32_t y,
                          int32_t left, int32_t top, int32_t right, int32_t bottom) {
    image_draw(image,(uint32_t*)g_master_backbuffer,fb->width,fb->height,fb->pitch/4,
               x,y,left,top,right,bottom);
}

// Optional precomputed wallpaper backing store (same size as framebuffer).
// When present, the compositor samples wallpaper pixels from this buffer
// instead of a flat teal fill for the desktop background.
static uint32_t* g_wallpaper = nullptr;
static WallpaperConfig g_wallpaper_config={"/share/wall.raw",WALL_STRETCH};

static inline uint32_t wm_wallpaper_sample(uint32_t x, uint32_t y) {
    // Fallback color if framebuffer is not ready
    if (!fb) return 0xFF008080;

    // Radial "sunrise" gradient with a soft vignette and scanline bands.
    // All integer math: no libm or floating point required.
    uint32_t W = fb->width;
    uint32_t H = fb->height;
    uint32_t cx = W / 2;
    uint32_t cy = (H * 3) / 5; // Slightly below center for a horizon feel

    int32_t dx = (int32_t)x - (int32_t)cx;
    int32_t dy = (int32_t)y - (int32_t)cy;
    uint64_t dist2 = (uint64_t)dx * (uint64_t)dx + (uint64_t)dy * (uint64_t)dy;
    uint64_t max_dx = (uint64_t)cx * (uint64_t)cx;
    uint64_t max_dy = (uint64_t)cy * (uint64_t)cy;
    uint64_t max_dist2 = max_dx + max_dy;
    if (max_dist2 == 0) max_dist2 = 1;

    // 0 (center) → 255 (far corners)
    uint32_t t = (uint32_t)((dist2 * 255) / max_dist2);
    if (t > 255) t = 255;

    // Base gradient: deep blue at bottom → purple/azure toward top
    // Interpolate between two ARGB colors purely in integer space.
    uint32_t top_col    = 0xFF3A2F6C; // near zenith
    uint32_t bottom_col = 0xFF071726; // horizon band

    // Flip t so center is brightest
    uint32_t u = 255 - t;

    uint8_t r_top = (uint8_t)((top_col    >> 16) & 0xFF);
    uint8_t g_top = (uint8_t)((top_col    >>  8) & 0xFF);
    uint8_t b_top = (uint8_t)((top_col         ) & 0xFF);
    uint8_t r_bot = (uint8_t)((bottom_col >> 16) & 0xFF);
    uint8_t g_bot = (uint8_t)((bottom_col >>  8) & 0xFF);
    uint8_t b_bot = (uint8_t)((bottom_col      ) & 0xFF);

    uint8_t r = (uint8_t)(r_bot + ((int32_t)(r_top - r_bot) * (int32_t)u) / 255);
    uint8_t g = (uint8_t)(g_bot + ((int32_t)(g_top - g_bot) * (int32_t)u) / 255);
    uint8_t b = (uint8_t)(b_bot + ((int32_t)(b_top - b_bot) * (int32_t)u) / 255);

    // Vertical vignette: darken top/bottom edges slightly
    uint32_t vy = (y * 255) / (H ? H : 1);
    uint32_t v_factor = 220 + (vy > 128 ? (vy - 128) : (128 - vy)) / 6;
    if (v_factor > 255) v_factor = 255;
    r = (uint8_t)((uint32_t)r * v_factor / 255);
    g = (uint8_t)((uint32_t)g * v_factor / 255);
    b = (uint8_t)((uint32_t)b * v_factor / 255);

    // Subtle scanline banding: every 3rd line is slightly darker
    if ((y % 3u) == 0u) {
        r = (uint8_t)((uint32_t)r * 230 / 255);
        g = (uint8_t)((uint32_t)g * 230 / 255);
        b = (uint8_t)((uint32_t)b * 230 / 255);
    }

    return 0xFF000000 | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static inline void wm_init_wallpaper() {
    // If a raw wallpaper was already provided (e.g., from a Limine module),
    // keep it and skip the procedural generator.
    if (g_wallpaper) return;
    if (!fb) return;
    uint32_t W = fb->width;
    uint32_t H = fb->height;
    if (!W || !H) return;

    uint64_t total_px = (uint64_t)W * (uint64_t)H;
    g_wallpaper = (uint32_t*)kmalloc(total_px * sizeof(uint32_t));
    if (!g_wallpaper) return;

    for (uint32_t y = 0; y < H; y++) {
        uint32_t* row = g_wallpaper + (uint64_t)y * W;
        for (uint32_t x = 0; x < W; x++) {
            row[x] = wm_wallpaper_sample(x, y);
        }
    }
}

#include "wallpaper.h"

// Decode into a private buffer; publish only a complete validated wallpaper.
static bool wm_load_wallpaper_from_raw(const uint8_t* data, uint64_t size) {
    if (!fb || !fb->width || !fb->height || fb->width > 16384 || fb->height > 16384) return false;
    uint32_t* replacement = (uint32_t*)kmalloc((uint64_t)fb->width * fb->height * 4);
    if (!replacement) return false;
    Image decoded{};
    bool standard=image_decode(data,size,&decoded);
    bool ok=standard;
    if (ok) {
        auto layout=wallpaper_layout(decoded.width,decoded.height,fb->width,fb->height,g_wallpaper_config.mode);
        for(unsigned y=0;y<fb->height;++y)for(unsigned x=0;x<fb->width;++x)
            replacement[(uint64_t)y*fb->width+x]=wallpaper_pixel(decoded.pixels,decoded.width,decoded.height,layout,x,y);
    } else if (!standard) {
        bool encoded=(size>=8 && wallpaper_u32(data)==0x474e5089 && wallpaper_u32(data+4)==0x0a1a0a0d) ||
                     (size>=2 && data[0]==255 && data[1]==216);
        if (!encoded) ok=wallpaper_decode(data,size,fb->width,fb->height,replacement);
    }
    image_free(&decoded);
    if (!ok) {
        kfree(replacement);
        return false;
    }
    // Boot-only publication before desktop rendering starts. Runtime changes
    // use desktop_service.h and retire the previous buffer at a frame boundary.
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    uint32_t* previous = g_wallpaper;
    g_wallpaper = replacement;
    kfree(previous);
    wm_dirty_add(0, fb->width - 1, 0, fb->height - 1);
    g_needs_refresh = true;
    if (flags & (1u << 9)) __asm__ volatile("sti" ::: "memory");
    return true;
}

static bool wm_load_wallpaper_file(const char* path) {
    file f{};
    if (vfs_open(path, 0, &f) != 0) {
        print((char*)"[wallpaper] Cannot open configured asset:");
        print((char*)path);
        return false;
    }
    uint64_t size = f.vn->size;
#if BOOT_DIAGNOSTICS
    char asset_size[32]; to_str(size, asset_size);
    print((char*)"[wallpaper] Asset bytes:"); print(asset_size);
#endif
    // Bound allocations even when disk metadata is corrupt.
    uint8_t* data = size && size <= 64 * 1024 * 1024 ? (uint8_t*)kmalloc(size) : nullptr;
    uint64_t loaded = 0;
    uint64_t started = rdtsc_val();
    uint64_t budget = _usb_tsc_hz() * 15;
    while (data && loaded < size) {
        if (rdtsc_val() - started >= budget) {
            print((char*)"[wallpaper] Disk read timed out; keeping fallback.");
            break;
        }
        uint64_t chunk = size - loaded;
        if (chunk > 65536) chunk = 65536;
        uint64_t count = vfs_read(&f, data + loaded, chunk);
        if (count != chunk) {
            print((char*)"[wallpaper] Short/failed disk read; loaded bytes:");
            char amount[32]; to_str(loaded + count, amount); print(amount);
            break;
        }
        loaded += count;
        boot_splash_tick();
    }
#if BOOT_DIAGNOSTICS
    char elapsed[32];
    to_str((rdtsc_val() - started) / (_usb_tsc_hz() / 1000), elapsed);
    print((char*)"[wallpaper] Disk-read milliseconds:"); print(elapsed);
    uint64_t decode_started = rdtsc_val();
#endif
    bool ok = data && loaded == size && wm_load_wallpaper_from_raw(data, size);
#if BOOT_DIAGNOSTICS
    to_str((rdtsc_val() - decode_started) / (_usb_tsc_hz() / 1000), elapsed);
    print((char*)"[wallpaper] Decode/scale milliseconds:"); print(elapsed);
#endif
    vfs_close(&f);
    if (data) kfree(data);
    return ok;
}

// Boot-only selection: publish the atlas before the shell/compositor starts.
static ttf::Atlas* g_desktop_font = nullptr;
static void wm_load_disk_font() {
    char path[256]; strcpy(path, "/share/fonts/selawk.ttf");
    file config{};
    if (vfs_open("/etc/font.cfg", 0, &config) == 0) {
        uint64_t n = config.vn->size;
        bool valid = n && n < sizeof(path) && vfs_read(&config, path, n) == n;
        vfs_close(&config);
        if (valid) {
            path[n] = 0;
            while (n && (path[n-1] == '\r' || path[n-1] == '\n')) path[--n] = 0;
            valid = n && path[0] == '/';
            for (uint64_t i=0; i<n; ++i) if ((uint8_t)path[i] < 32) valid = false;
        }
        if (!valid) { print((char*)"[font] Invalid /etc/font.cfg; using built-in Selawik."); return; }
    }
    file source{};
    if (vfs_open(path, 0, &source) != 0) {
        print((char*)"[font] Font unavailable; using built-in Selawik."); return;
    }
    uint64_t size = source.vn->size;
    uint8_t* data = size && size <= ttf::max_file ? (uint8_t*)kmalloc(size) : nullptr;
    uint64_t loaded = 0, started = rdtsc_val();
    while (data && loaded < size && rdtsc_val() - started < _usb_tsc_hz()*15) {
        uint64_t chunk = size-loaded; if (chunk>65536) chunk=65536;
        if (vfs_read(&source, data+loaded, chunk) != chunk) break;
        loaded += chunk; boot_splash_tick();
    }
    vfs_close(&source);
    ttf::Atlas* atlas = data && loaded == size ? (ttf::Atlas*)kmalloc(sizeof(ttf::Atlas)) : nullptr;
    ttf::Scratch* scratch = atlas ? (ttf::Scratch*)kmalloc(sizeof(ttf::Scratch)) : nullptr;
    bool ok = scratch && ttf::bake(data, size, *atlas, *scratch);
    kfree(scratch); kfree(data);
    if (!ok) { kfree(atlas); print((char*)"[font] Invalid/unreadable font; using built-in Selawik."); return; }
    g_desktop_font = atlas;
    ui_active_fonts = atlas->fonts; ui_active_font_count = 8;++g_decoration_epoch;
    print((char*)"[font] Loaded desktop font:"); print(path);
}

// Legacy path-only config remains valid; a second line selects placement.
static void wm_load_disk_wallpaper() {
    char path[256];
    strcpy(path, "/share/wall.raw");
    file config{};
    if (vfs_open("/etc/desktop.cfg", 0, &config) == 0) {
        char setting[281];
        uint64_t size = config.vn->size;
        if (size > 0 && size < sizeof(setting) && vfs_read(&config, setting, size) == size) {
            WallpaperConfig parsed{};
            if(wallpaper_config_parse(setting,size,parsed)){g_wallpaper_config=parsed;strcpy(path,parsed.path);}
        }
        vfs_close(&config);
    }
    print((char*)"[wallpaper] Loading disk asset...");
#if BOOT_DIAGNOSTICS
    uint64_t started = rdtsc_val();
#endif
    print((char*)(wm_load_wallpaper_file(path) ?
        "[wallpaper] Loaded disk asset into RAM." :
        "[wallpaper] Missing, unreadable or invalid asset; keeping fallback."));
#if BOOT_DIAGNOSTICS
    char elapsed[32];
    to_str((rdtsc_val() - started) / (_usb_tsc_hz() / 1000), elapsed);
    print((char*)"[wallpaper] Load attempt milliseconds:");
    print(elapsed);
#endif
}

// ── WIN_LOG: independent scrollable text window ──────────────────────────────
#define LOG_WIN_LINES 150
#define LOG_WIN_COLS  100
#define LOG_WIN_ROWS_VISIBLE 60
static uint32_t g_log_win_cols = 100;
static uint32_t g_log_rows_visible = 60;
static uint32_t g_log_stride = 800;
static uint32_t g_font_scale_100 = 100;
#define LOG_CHAR_W    8
#define LOG_CHAR_H    10
static int32_t  log_win_scroll = 0; // rows scrolled up (positive = older content)
static char     g_log_buf[LOG_WIN_LINES][LOG_WIN_COLS + 1];
static uint32_t g_log_line_count = 0;
static unsigned g_log_first_line = 0;
static bool g_log_redraw_pending = false;
static uint32_t* g_log_win_backbuffer = nullptr;
static int32_t  log_last_rendered_scroll = -1;

static inline void wm_get_win_rect(Window* win, WinRect* r) {
    r->visible = wm_window_shown(win);
    r->x1 = win->x;
    r->y1 = win->y - (int32_t)g_title_h;
    r->x2 = win->x + (int32_t)win->w;
    r->y2 = win->y + (int32_t)win->h;
}

static inline void wm_get_win_rect_from_pos(Window* win, int32_t x, int32_t y, int32_t* fx, int32_t* fy, int32_t* fw, int32_t* fh) {
    *fx = x;
    *fy = y - (int32_t)g_title_h;
    *fw = win->w;
    *fh = win->h + (int32_t)g_title_h;
}

static void wm_log_render_line_to_buffer(int32_t line_idx, int32_t buffer_row) {
    if (!g_log_win_backbuffer) return;
    uint32_t stride = g_log_stride;
    const char* line = g_log_buf[(g_log_first_line+line_idx)%LOG_WIN_LINES];
    uint32_t py = buffer_row * LOG_CHAR_H;
    uint32_t row_color = (line_idx % 2 == 0) ? 0xFFCCDDFF : 0xFFAABBDD;

    // Clear background for the entire stride to avoid artifacts
    for (int r = 0; r < LOG_CHAR_H; r++) {
        memset_32(g_log_win_backbuffer + (py + r) * stride, 0xFF0a0a14, stride);
    }

    for (int c = 0; line[c] && c < (int32_t)g_log_win_cols; c++) {
        uint32_t px = c * LOG_CHAR_W;
        uint8_t* glyph = (uint8_t*)font8x8_basic[(uint8_t)line[c]];
        for (int r = 0; r < 8; r++) {
            uint32_t* buf_row = g_log_win_backbuffer + (py + r) * stride + px;
            for (int b = 0; b < 8; b++) {
                if (glyph[r] & (1 << b)) buf_row[b] = row_color;
            }
        }
    }
}

static void wm_log_render_to_buffer() {
    if (!g_log_win_backbuffer) return;
    if (log_win_scroll == log_last_rendered_scroll) return;

    uint32_t stride = g_log_stride;
    uint32_t bh = g_log_rows_visible * LOG_CHAR_H;

    // Delta-scroll optimization: if we moved by exactly 1 line, memmove and draw 1 line
    int32_t delta = log_win_scroll - log_last_rendered_scroll;
    if (log_last_rendered_scroll != -1 && delta == 1) {
        // Scrolled DOWN (content moves UP)
        memmove(g_log_win_backbuffer, g_log_win_backbuffer + stride * LOG_CHAR_H, stride * (g_log_rows_visible - 1) * LOG_CHAR_H * 4);
        wm_log_render_line_to_buffer(log_win_scroll + (int32_t)g_log_rows_visible - 1, (int32_t)g_log_rows_visible - 1);
    } else if (log_last_rendered_scroll != -1 && delta == -1) {
        // Scrolled UP (content moves DOWN)
        memmove(g_log_win_backbuffer + stride * LOG_CHAR_H, g_log_win_backbuffer, stride * (g_log_rows_visible - 1) * LOG_CHAR_H * 4);
        wm_log_render_line_to_buffer(log_win_scroll, 0);
    } else {
        // Full refresh
        memset_32(g_log_win_backbuffer, 0xFF0a0a14, stride * bh);
        for (int32_t r = 0; r < (int32_t)g_log_rows_visible; r++) {
            int32_t line_idx = log_win_scroll + r;
            if (line_idx >= 0 && line_idx < (int32_t)g_log_line_count)
                wm_log_render_line_to_buffer(line_idx, r);
        }
    }
    log_last_rendered_scroll = log_win_scroll;
}

static void wm_log_init() {
    g_log_first_line=0;
    for (int i = 0; i < LOG_WIN_LINES; i++) {
        // Fill with sample text so we have content to scroll
        const char* prefix = "Log line ";
        int j = 0;
        while (prefix[j] && j < LOG_WIN_COLS) { g_log_buf[i][j] = prefix[j]; j++; }
        // Append line number
        uint32_t n = i + 1;
        char tmp[8]; int tl = 0;
        if (n == 0) { tmp[tl++] = '0'; }
        else { uint32_t x = n; while (x) { tmp[tl++] = '0' + x % 10; x /= 10; } }
        for (int k = tl - 1; k >= 0 && j < LOG_WIN_COLS; k--) g_log_buf[i][j++] = tmp[k];
        // Pad rest with info chars to make lines visually substantial
        const char* info = " | compositor test | abcdefghijklmnop";
        int il = 0;
        while (info[il] && j < LOG_WIN_COLS) { g_log_buf[i][j] = info[il]; j++; il++; }
        g_log_buf[i][j] = '\0';
    }
    g_log_line_count = LOG_WIN_LINES;
    
    g_log_stride = g_log_win_cols * LOG_CHAR_W;
    if (g_win_log && g_win_log->buffer) {
        g_log_win_backbuffer = g_win_log->buffer;
    } else {
        uint32_t total_px = g_log_stride * (g_log_rows_visible * LOG_CHAR_H);
        g_log_win_backbuffer = (uint32_t*)kmalloc(total_px * 4);
    }
    wm_log_render_to_buffer();
    if (g_win_log) wm_surface_damage_all(g_win_log);
}

void wm_log_append(const char* s) {
    if (!s) return;
    
    TtyIrqGuard guard;
    if (g_log_line_count == LOG_WIN_LINES) {
        g_log_first_line=(g_log_first_line+1)%LOG_WIN_LINES;
        --g_log_line_count;
    }
    char* dst = g_log_buf[(g_log_first_line+g_log_line_count)%LOG_WIN_LINES];
    uint32_t i = 0;
    while (s[i] && i < LOG_WIN_COLS) {
        if (s[i] == '\n' || s[i] == '\r') break; // single line only
        dst[i] = s[i];
        i++;
    }
    dst[i] = '\0';
    g_log_line_count++;
    
    // 3. Auto-scroll to bottom
    int32_t max_scroll = (int32_t)g_log_line_count - (int32_t)g_log_rows_visible;
    if (max_scroll < 0) max_scroll = 0;
    log_win_scroll = max_scroll;
    
    log_last_rendered_scroll = -1;
    g_log_redraw_pending = true;
}

static void wm_log_scroll(int delta) {
    log_win_scroll += delta;
    if (log_win_scroll < 0) log_win_scroll = 0;
    int32_t max_scroll = (int32_t)g_log_line_count - (int32_t)g_log_rows_visible;
    if (max_scroll < 0) max_scroll = 0;
    if (log_win_scroll > max_scroll) log_win_scroll = max_scroll;
    
    g_log_redraw_pending = true;
}


static inline void wm_draw_mono_char(uint32_t x, uint32_t y, char c, uint32_t color, uint32_t scale_100 = 100) {
    if (!g_master_backbuffer || (uint32_t)c > 127) return;
    uint8_t* glyph = (uint8_t*)font8x8_basic[(uint8_t)c];
    
    if (scale_100 == 150) {
        // 1.5x custom pattern (8px -> 12px)
        for (int r = 0; r < 8; r++) {
            int dr = (r / 2) * 3 + (r % 2 == 1 ? 2 : 0);
            int rh = (r % 2 == 0) ? 2 : 1;
            for (int rsy = 0; rsy < rh; rsy++) {
                uint32_t dy = y + (uint32_t)(dr + rsy);
                if (dy >= fb->height) continue;
                uint32_t* row = (uint32_t*)(g_master_backbuffer + (uint64_t)dy * fb->pitch);
                for (int b = 0; b < 8; b++) {
                    if (glyph[r] & (1 << b)) {
                        int db = (b / 2) * 3 + (b % 2 == 1 ? 2 : 0);
                        int bw = (b % 2 == 0) ? 2 : 1;
                        for (int bsx = 0; bsx < bw; bsx++) {
                            uint32_t dx = x + (uint32_t)(db + bsx);
                            if (dx < fb->width) row[dx] = color;
                        }
                    }
                }
            }
        }
    } else {
        // Generic integer scaling
        uint32_t s = scale_100 / 100;
        if (s < 1) s = 1;
        for (int r = 0; r < 8; r++) {
            for (uint32_t sy = 0; sy < s; sy++) {
                uint32_t dy = y + r * s + sy;
                if (dy >= fb->height) continue;
                uint32_t* row = (uint32_t*)(g_master_backbuffer + (uint64_t)dy * fb->pitch);
                for (int b = 0; b < 8; b++) {
                    if (glyph[r] & (1 << b)) {
                        for (uint32_t sx = 0; sx < s; sx++) {
                            uint32_t dx = x + b * s + sx;
                            if (dx < fb->width) row[dx] = color;
                        }
                    }
                }
            }
        }
    }
}

static inline void wm_draw_mono_string(uint32_t x, uint32_t y, const char* s, uint32_t color, uint32_t scale_100 = 100) {
    uint32_t char_w = (8 * scale_100) / 100;
    for (int i = 0; s[i]; i++) {
        wm_draw_mono_char(x + i * char_w, y, s[i], color, scale_100);
    }
}

// Selawik UI typography. Shell, boot log and diagnostics keep the bitmap font.
static int32_t g_ui_clip_left = 0, g_ui_clip_top = 0, g_ui_clip_right = 0, g_ui_clip_bottom = 0;
static const UiFont* wm_ui_font(uint32_t scale_100 = 100) {
    uint32_t base = !fb || fb->height < 600 ? 12 : fb->height < 900 ? 14 : 16;
    return ui_font_for_pixels((base * scale_100 + 50) / 100);
}
static uint32_t wm_text_height(uint32_t scale_100 = 100) { return wm_ui_font(scale_100)->height; }
static int32_t wm_text_width(const char* text, uint32_t scale_100 = 100) {
    return ui_text_width(wm_ui_font(scale_100), text);
}
// Both hit testing and painting use the same measured flyout. At 1440p
// the UI font grows by 50% while the menu scales by only a third.
static int wm_power_label_offset(){return wm_menu_scale(20,16)+22;}
static int wm_sleep_reason_offset(){
    return wm_power_label_offset()+wm_text_width("Sleep",g_font_scale_100)+wm_menu_pad();
}
static VisibleRect wm_power_panel(VisibleRect button,int menu_width,SleepBlock block){
    int bottom=button.y1-5;
    int width=wm_menu_scale(242,220);
    if(block!=SleepBlock::None){
        int needed=wm_sleep_reason_offset()+wm_text_width(wm_sleep_block_label(block),g_font_scale_100)+12;
        if(width<needed)width=needed;
    }
    int available=menu_width-2*wm_menu_pad();
    if(width>available)width=available;
    return {button.x2-width,bottom-3*wm_power_row_height()-12,button.x2,bottom};
}
struct ClipboardPreview {
    char lines[2][96];
    bool pinned;
};
static void wm_clipboard_preview(const TextClipboard::Entry& entry,ClipboardPreview& preview,
                                 const UiFont* font,int width){
    preview.pinned=entry.pinned;
    unsigned offset=0;
    for(int row=0;row<2;++row){
        auto& line=preview.lines[row];
        unsigned n=0,wrap_length=0,wrap_offset=0;
        int used=0;
        while(offset<entry.length&&n<sizeof(line)-4){
            unsigned char c=entry.bytes[offset];
            if(c=='\r'){++offset;continue;}
            if(c=='\n'){++offset;break;}
            if(c<32||c==127)c=' ';
            int advance=ui_font_glyph(font,c)->advance;
            if(used+advance>width&&n){
                if(!row&&wrap_length){offset=wrap_offset;n=wrap_length;}
                break;
            }
            if(c==' '&&n){wrap_offset=offset+1;wrap_length=n;}
            line[n++]=c;++offset;used+=advance;
        }
        if(row==1&&offset<entry.length){
            int dots=3*ui_font_glyph(font,'.')->advance;
            while(n&&(line[n-1]==' '||used+dots>width))used-=ui_font_glyph(font,line[--n])->advance;
            line[n++]='.';line[n++]='.';line[n++]='.';
        }
        line[n]=0;
    }
}
static void wm_draw_string(int32_t x, int32_t y, const char* text, uint32_t color,
                           uint32_t scale_100 = 100, int32_t max_width = -1) {
    if (!fb || !g_master_backbuffer || !text || max_width == 0) return;
    int32_t right = g_ui_clip_right;
    if (max_width > 0 && x + max_width < right) right = x + max_width;
    char shortened[128];
    if (max_width > 0 && wm_text_width(text, scale_100) > max_width) {
        int32_t width = 0, dots = wm_text_width("...", scale_100);
        unsigned n = 0;
        while (text[n] && n < sizeof(shortened) - 4) {
            unsigned advance = ui_font_glyph(wm_ui_font(scale_100), (uint8_t)text[n])->advance;
            if (width + (int32_t)advance + dots > max_width) break;
            width += advance; shortened[n] = text[n]; ++n;
        }
        if (dots <= max_width) { shortened[n++] = '.'; shortened[n++] = '.'; shortened[n++] = '.'; }
        shortened[n] = 0;
        text = shortened;
    }
    ui_text_draw((uint32_t*)g_master_backbuffer, fb->width, fb->height, fb->pitch / 4,
                 wm_ui_font(scale_100), x, y, text, color, g_ui_clip_left, g_ui_clip_top, right, g_ui_clip_bottom);
}
static void wm_draw_char(int32_t x, int32_t y, char c, uint32_t color, uint32_t scale_100 = 100) {
    char text[2]; text[0] = c; text[1] = 0;
    wm_draw_string(x, y, text, color, scale_100);
}
static uint32_t wm_clock_scale() { return g_font_scale_100 * 85 / 100; }

// ─── Taskbar clock (tray) ────────────────────────────────────────────────────
// The time comes from rtc.h (g_clock, refreshed by the compositor thread). Drawing only reads that cache.
// Tray width follows the font scale; the widest line is "10:59:59 PM" (11 chars) or the date "2026-11-06" (10).
static unsigned g_desktop_fps=0;
static inline int32_t wm_clock_width() {
    uint32_t scale = wm_clock_scale();
    int32_t time_width = wm_text_width(CLOCK_SHOW_SECONDS ? "88:88:88 PM" : "88:88 PM", scale);
    int32_t date_width = wm_text_width("8888-88-88", scale);
    return (time_width > date_width ? time_width : date_width) + 20;
}
static inline int32_t wm_fps_width() {
    return wm_text_width("888 FPS",wm_clock_scale())+16;
}
static bool wm_wifi_present=false,wm_wifi_address_ready=false;
static bool wm_ethernet_connected=false;
static bool (*wm_open_ethernet_settings)()=nullptr;
static NetworkWifiStatus wm_wifi_status{};
static void (*wm_disconnect_wifi)()=nullptr;
static void (*wm_enable_wifi)(bool)=nullptr;
static inline int32_t wm_tray_w() {
    return wm_clock_width()+wm_fps_width()+g_taskbar_h*((battery::value.detected?2:1)+(wm_wifi_present?1:0)+(wm_ethernet_connected?1:0));
}
static int wm_volume_tray_x(){return (int)fb->width-6-wm_clock_width()-g_taskbar_h;}
static int wm_battery_tray_x(){return wm_volume_tray_x()-g_taskbar_h;}
static int wm_wifi_tray_x(){return wm_volume_tray_x()-g_taskbar_h*(battery::value.detected?2:1);}
static int wm_ethernet_tray_x(){return wm_wifi_tray_x()-(wm_wifi_present?g_taskbar_h:0);}
static bool (*wm_open_wifi_settings)()=nullptr;
static unsigned wm_wifi_strength(){
    if(!wm_wifi_status.selected)return 0;
    int signal=wm_wifi_status.signal_dbm;
    return signal>=0?0:signal>=-60?3:signal>=-72?2:1;
}
static unsigned wm_wifi_phase=0;
static void wm_draw_network_icon(int x,int y,int size,bool wired,int min_y,int max_y){
    const bool off=wm_wifi_status.state==NET_WIFI_SESSION_DISABLED||!wm_wifi_status.available;
    const WifiTrayIcon icon(off,wm_wifi_status.selected,wm_wifi_strength(),wm_wifi_phase);
    for(int py=0;py<size;++py){
        int yy=y+py;if(yy<min_y||yy>max_y||yy<g_ui_clip_top||yy>=g_ui_clip_bottom||yy<0||yy>=(int)fb->height)continue;
        for(int px=0;px<size;++px){
            int xx=x+px;if(xx<g_ui_clip_left||xx>=g_ui_clip_right||xx<0||xx>=(int)fb->width)continue;
            unsigned alpha=wired?EthernetTrayIcon{}.coverage(px,py,size):icon.coverage(px,py,size);
            if(!alpha)continue;
            auto* pixel=(uint32_t*)(g_master_backbuffer+(uint64_t)yy*fb->pitch)+xx;
            uint32_t color=0xff000000;
            for(unsigned shift=0;shift<24;shift+=8)
                color|=(((((*pixel>>shift)&255)*(64-alpha)+0xee*alpha+32)/64)<<shift);
            *pixel=color;
        }
    }
}
static void wm_draw_volume_icon(int x,int y,int size,unsigned percent,bool muted,int min_y,int max_y){
    for(int py=0;py<size;++py){
        int yy=y+py;if(yy<min_y||yy>max_y||yy<g_ui_clip_top||yy>=g_ui_clip_bottom||yy<0||yy>=(int)fb->height)continue;
        for(int px=0;px<size;++px){
            int xx=x+px;if(xx<g_ui_clip_left||xx>=g_ui_clip_right||xx<0||xx>=(int)fb->width)continue;
            unsigned alpha=volume_icon_coverage(percent,muted,px,py,size);if(!alpha)continue;
            uint32_t* pixel=(uint32_t*)(g_master_backbuffer+(uint64_t)yy*fb->pitch)+xx;
            uint32_t color=0xff000000;
            for(unsigned shift=0;shift<24;shift+=8)color|=(((((*pixel>>shift)&255)*(16-alpha)+0xee*alpha+8)/16)<<shift);
            *pixel=color;
        }
    }
}
static int32_t wm_tray_damage_left(){
    int32_t x=(int32_t)fb->width-wm_tray_w()-14;
    return x>0?x:0;
}

// Mark the tray (plus the 2px separator left of it) dirty so the compositor repaints the clock.
static inline void wm_clock_damage() {
    if (!fb) return;
    int32_t x1 = wm_tray_damage_left();
    int32_t y1 = (int32_t)fb->height - (int32_t)g_taskbar_h;
    if (y1 < 0) y1 = 0;
    wm_dirty_add((uint32_t)x1, fb->width - 1, (uint32_t)y1, fb->height - 1);
    g_needs_refresh = true;
}

static uint64_t g_titlebar_cache_renders=0,g_titlebar_cache_hits=0,g_titlebar_cache_bytes=0;
static int g_titlebar_hover_win=0,g_titlebar_hover_control=WINDOW_NO_CONTROL;
static void wm_draw_window_chrome(Window* win,int x,int y,int width,int min_y,int max_y,const Image& icon) {
    if(!fb||!g_master_backbuffer)return;
    VisibleRect clip{g_ui_clip_left,min_y,g_ui_clip_right,max_y+1};
    if(!visibility_valid(visibility_intersect({x,y,x+width,y+(int)g_title_h},clip)))return;
    TitleBarKey key{};key.width=width;key.height=g_title_h;key.font=wm_ui_font(g_font_scale_100);
    key.icon=icon;key.resource_epoch=g_decoration_epoch;key.focused=win->id==g_focused_win_id;
    key.closable=win->closable;key.maximized=win->maximized;
    key.hover=win->id==g_titlebar_hover_win?g_titlebar_hover_control:WINDOW_NO_CONTROL;
    for(unsigned i=0;i<sizeof(key.title);++i){key.title[i]=win->title[i];if(!win->title[i])break;}
    TitleBarTarget target{(uint32_t*)g_master_backbuffer,(int)fb->width,(int)fb->height,(int)fb->pitch/4};
    uint64_t bytes=(uint64_t)width*g_title_h*4;
    if(width<=0||g_title_h>256||bytes>2*1024*1024){title_bar_render(key,target,x,y,clip);return;}
    auto* cache=win->titlebar_cache;
    if(!cache){
        cache=(TitleBarCache*)kmalloc(sizeof(TitleBarCache));
        if(cache){memset(cache,0,sizeof(*cache));win->titlebar_cache=cache;}
    }
    if(!cache){title_bar_render(key,target,x,y,clip);return;}
    if(cache->capacity<bytes){
        auto* pixels=(uint32_t*)kmalloc(bytes);
        if(!pixels){title_bar_render(key,target,x,y,clip);return;}
        g_titlebar_cache_bytes-=cache->capacity;kfree(cache->pixels);
        cache->pixels=pixels;cache->capacity=bytes;cache->valid=false;g_titlebar_cache_bytes+=bytes;
    }
    if(!cache->valid||!title_bar_equal(cache->key,key)){
        title_bar_render(key,{cache->pixels,width,(int)g_title_h,width},0,0,{0,0,width,(int)g_title_h});
        cache->key=key;cache->valid=true;++g_titlebar_cache_renders;
    }else ++g_titlebar_cache_hits;
    title_bar_blit(cache->pixels,width,g_title_h,target,x,y,clip);
}

// =============================================================================
//  OVERLAY LAYER — cursor + ghost drag outlines
//
//  These are painted DIRECTLY onto VRAM. master_backbuffer is ALWAYS
//  cursor-free. This decouples cursor speed from compositor cost entirely,
//  the same way a hardware sprite overlay works.
// =============================================================================

// Currently live on VRAM beyond master_backbuffer:
static OverlayFrame g_presented_overlay{{-999,-999,0,0},{},0};
static bool g_gpu_present_pending=false;
static uint32_t wm_cursor_color(unsigned edges,int x,int y,uint8_t buttons);
static const uint32_t* wm_cursor_sprite(const OverlayCursor& cursor);
static bool (*g_hw_cursor_update)(const OverlayCursor&)=nullptr;
static unsigned wm_cursor_edges(int mx,int my);

static bool wm_cursor_hidden(){
    Window* focused=wm_find_window(g_focused_win_id);
    return (focused&&focused->fullscreen_hide_cursor&&wm_fullscreen_active())||
           wm_relative_active();
}

static bool wm_update_hardware_cursor(){
    if(!g_hw_cursor_update)return false;
    TtyIrqGuard guard;
    if(!g_hw_cursor_update)return false;
    OverlayCursor cursor{-999,-999,0,0};
    if(!wm_cursor_hidden()){
        int x=g_mouse_x,y=g_mouse_y;
        cursor={x,y,wm_cursor_edges(x,y),g_mouse_buttons};
    }
    return g_hw_cursor_update(cursor);
}

static void wm_capture_overlay(OverlayFrame* frame,const OverlayCursor& cursor) {
    static_assert(OverlayFrame::capacity>=MAX_WINDOWS);
    frame->cursor=cursor;frame->count=0;frame->badge={};frame->selection={};
    {TtyIrqGuard guard;
    if(auto* win=wm_find_window(g_snip_outline_owner))
        if(win->snip_overlay&&wm_window_shown(win)&&g_focused_win_id==win->id&&
           !g_clipboard_open&&!g_menu_open&&!wm_taskbar_popup_open())frame->selection=g_snip_outline;
    }
    if(nvidia::damage::active && nvidia::damage::events.enabled && !nvidia::damage::events.hardware)
        nvidia::damage::events.latest={cursor.x,cursor.y,cursor.edges,cursor.buttons};
    if(wm_update_hardware_cursor()||wm_cursor_hidden()){
        frame->cursor.x=-999;
        frame->cursor.y=-999;
        frame->cursor.edges=0;
        frame->cursor.buttons=0;
    }
    if(g_file_exchange.preview_count){int x=cursor.x+18,y=cursor.y+18;
        if(x+DRAG_BADGE_WIDTH>(int)fb->width)x=cursor.x-DRAG_BADGE_WIDTH-12;
        if(y+DRAG_BADGE_HEIGHT>(int)fb->height)y=cursor.y-DRAG_BADGE_HEIGHT-12;
        if(x<0)x=0;if(y<0)y=0;
        frame->badge={x,y,g_file_exchange.preview_count,g_file_exchange.feedback_mode};
    }
    for(int i=0;i<g_window_count;++i){
        Window* win=g_window_list[i];
        if(!win||!wm_window_shown(win)||(!win->ghost_dragging&&!win->resize_edges))continue;
        auto& r=frame->outlines[frame->count++];
        wm_get_win_rect_from_pos(win,win->ghost_x,win->ghost_y,&r.x,&r.y,&r.w,&r.h);
        if(win->resize_edges){r.w=win->ghost_w;r.h=win->ghost_h+(int)g_title_h;}
    }
}
static inline void vram_present_span(int left,int right,int y,const OverlayFrame& frame) {
    OverlayTarget target{(uint8_t*)fb->address,g_master_backbuffer,(int)fb->width,(int)fb->height,(int)fb->pitch,nvidia::damage::mark};
    overlay_render_span(target,left,right,y,frame,wm_cursor_sprite(frame.cursor));
}
// Draw a 2px ghost outline rectangle directly to VRAM (not master_backbuffer).
static inline void vram_draw_outline(int32_t x, int32_t y,
                                      int32_t w, int32_t h) {
    if (!fb) return;
    if(nvidia::damage::active)nvidia::damage::collected.full();
    uint32_t* vram = (uint32_t*)fb->address;
    uint32_t  P    = fb->pitch / 4;
    int32_t   x2   = x + w - 1, y2 = y + h - 1;

    const uint32_t outer = 0xFFFFFFFF, inner = 0xFF888888;

    auto safe_hline = [&](int32_t lx1, int32_t lx2, int32_t ly, uint32_t c) {
        if (ly < 0 || (uint32_t)ly >= fb->height) return;
        if (lx1 < 0) lx1 = 0;
        if ((uint32_t)lx2 >= fb->width) lx2 = (int32_t)fb->width - 1;
        uint32_t* row = vram + (uint64_t)ly * P;
        for (int32_t lx = lx1; lx <= lx2; lx++) row[lx] = c;
    };
    auto safe_vline = [&](int32_t lx, int32_t ly1, int32_t ly2, uint32_t c) {
        if (lx < 0 || (uint32_t)lx >= fb->width) return;
        for (int32_t ly = ly1; ly <= ly2; ly++) {
            if (ly < 0 || (uint32_t)ly >= fb->height) continue;
            vram[ly * P + lx] = c;
        }
    };

    safe_hline(x,   x2,   y,    outer); safe_hline(x+1, x2-1, y+1,  inner);
    safe_hline(x,   x2,   y2,   outer); safe_hline(x+1, x2-1, y2-1, inner);
    safe_vline(x,   y+2,  y2-2, outer); safe_vline(x+1, y+2,  y2-2, inner);
    safe_vline(x2,  y+2,  y2-2, outer); safe_vline(x2-1,y+2,  y2-2, inner);
}

// ─── Rainbow Window Generator ───────────────────────────────────────────────

static inline uint32_t wm_rainbow_color(uint32_t x) {
    uint32_t h = (x / 2) % 360;
    uint32_t s = 255, v = 255;
    uint32_t r, g, b;
    uint32_t i = h / 60;
    uint32_t f = h % 60;
    uint32_t p = (v * (255 - s)) >> 8;
    uint32_t q = (v * (255 * 60 - s * f)) / (255 * 60);
    uint32_t t = (v * (255 * 60 - s * (60 - f))) / (255 * 60);
    switch (i) {
        case 0: r = v; g = t; b = p; break;
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = t; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
    return 0xFF000000 | (r << 16) | (g << 8) | b;
}

// Fast path (exactly equivalent to wm_draw_rainbow_content):
// pixel x of a rainbow row is g_rainbow_wide[(base_scroll + offset_x + x) % 720]. The colour
// depends only on x and the scroll, never on y, so the compositor builds ONE row and copies it
// to every other row instead of re-deriving ~600 identical rows per frame.
static inline void wm_fill_rainbow_row(uint32_t* dst, int32_t w, uint32_t base_scroll, uint32_t offset_x) {
    uint32_t pos = (uint32_t)(((uint64_t)base_scroll + offset_x) % 720u);
    while (w > 0) {
        uint32_t n = 720u - pos;
        if (n > (uint32_t)w) n = (uint32_t)w;
        memcpy(dst, &g_rainbow_wide[pos], (uint64_t)n * 4);
        dst += n; w -= (int32_t)n; pos = 0;
    }
}

static inline void wm_draw_rainbow_content(uint32_t* row, int32_t rw, uint32_t base_scroll, uint32_t offset_x) {
    uint32_t total = base_scroll + offset_x;
    uint32_t idx = (total / 2) % 360;
    uint32_t parity = total & 1;

    for (int32_t x = 0; x < rw; x++) {
        row[x] = g_rainbow_lut[idx];
        if (parity) {
            idx++;
            if (idx >= 360) idx = 0;
        }
        parity ^= 1;
    }
}

// Both compositor presentation and the direct VRAM overlay use this sprite.
// Resize cursors are centered on the actual edge/corner, unlike the arrow's tip.
static unsigned wm_cursor_edges(int mx,int my) {
    auto* focused=wm_find_window(g_focused_win_id);
    if(focused&&focused->snip_overlay&&wm_window_shown(focused))return CURSOR_CROSSHAIR;
    for(int i=0;i<g_window_count;++i)if(g_window_list[i]->resize_edges)return g_window_list[i]->resize_edges;
    if(g_menu_open){
        bool in_panel=false;
        wm_menu_hit_test(mx,my,&in_panel);
        if(in_panel)return 0;
    }
    for(int s=g_window_count-1;s>=0;--s){Window* win=g_window_list[g_window_order[s]];
        if(!win||!wm_window_shown(win))continue;
        if(mx>=win->x&&mx<win->x+win->w&&my>=win->y-(int)g_title_h&&my<win->y+win->h){
            if(win->maximized||window_control_hit(win->x,win->y-g_title_h,win->w,g_title_h,mx,my)>=0)return 0;
            return resize_hit({win->x,win->y,win->w,win->h},g_title_h,mx,my);
        }
    }
    return 0;
}
static uint32_t wm_cursor_color(unsigned edges,int x,int y,uint8_t buttons) {
    if(edges==CURSOR_CROSSHAIR)return selection_cursor_pixel(x,y);
    if(edges){unsigned pixel=resize_cursor_pixel(edges,x,y);
        return pixel==2?0xFFF8F3FF:pixel==1?0xFF17121E:0;}
    if(x<0||x>=CURSOR_W||y<0||y>=CURSOR_H)return 0;
    unsigned pixel=g_cursor_bitmap[y][x];
    return pixel==1?0xFFFFFFFF:pixel==2?((buttons&1)?0xFFFF0000:(buttons&2)?0xFF00FFFF:0xFF000000):0;
}
static const uint32_t* wm_cursor_sprite(const OverlayCursor& cursor) {
    static uint32_t pixels[CURSOR_SPRITE_SIZE*CURSOR_SPRITE_SIZE];
    static bool ready=false;static unsigned edges=0;static uint8_t buttons=0;
    if(!ready||edges!=cursor.edges||buttons!=cursor.buttons){
        for(int y=0;y<CURSOR_SPRITE_SIZE;++y)for(int x=0;x<CURSOR_SPRITE_SIZE;++x)
            pixels[y*CURSOR_SPRITE_SIZE+x]=wm_cursor_color(cursor.edges,x-CURSOR_SPRITE_ORIGIN,y-CURSOR_SPRITE_ORIGIN,cursor.buttons);
        edges=cursor.edges;buttons=cursor.buttons;ready=true;
    }
    return pixels;
}
// ─── Ghost frame geometry ────────────────────────────────────────────────────

static inline int wm_find_top_window(int32_t mx, int32_t my) {
    for (int s = g_window_count - 1; s >= 0; s--) {
        int idx = g_window_order[s];
        Window* win = g_window_list[idx];
        if (!win || !wm_window_shown(win)) continue;
        WinRect r; wm_get_win_rect(win, &r);
        if (mx >= r.x1 && mx < r.x2 && my >= r.y1 && my < r.y2) return idx;
    }
    return -1;
}

// Hover changes require scene damage even when only the pointer moved. Cache
// keys ignore absolute position, so moving a window reuses its title bitmap.
static void wm_titlebar_hover_damage() {
    static WindowControlRect previous{};
    TtyIrqGuard guard;
    int id=0,control=WINDOW_NO_CONTROL;WindowControlRect current{};
    int index=wm_find_top_window(g_mouse_x,g_mouse_y);
    if(index>=0){
        auto* win=g_window_list[index];
        control=window_control_hit(win->x,win->y-g_title_h,win->w,g_title_h,g_mouse_x,g_mouse_y);
        if(control==WINDOW_CLOSE&&!win->closable)control=WINDOW_NO_CONTROL;
        if(control!=WINDOW_NO_CONTROL){id=win->id;current=window_control_rect(win->x,win->y-g_title_h,win->w,g_title_h,control);}
    }
    if(id==g_titlebar_hover_win&&control==g_titlebar_hover_control&&
       current.x==previous.x&&current.y==previous.y&&current.w==previous.w&&current.h==previous.h)return;
    auto damage=[](WindowControlRect r){
        if(!fb||r.w<=0||r.h<=0)return;
        auto clipped=visibility_intersect({r.x,r.y,r.x+r.w,r.y+r.h},{0,0,(int)fb->width,(int)fb->height});
        if(visibility_valid(clipped))wm_dirty_add(clipped.x1,clipped.x2-1,clipped.y1,clipped.y2-1);
    };
    damage(previous);damage(current);previous=current;
    g_titlebar_hover_win=id;g_titlebar_hover_control=control;g_needs_refresh=true;
}

// Keep minimized state independent from workspace visibility.
static bool wm_switch_workspace(unsigned next,bool pointer_action=false){
    if(next>=g_workspace_count)return false;
    if(next==g_desktop_workspace)return true;
    if((g_mouse_buttons&&!pointer_action)||g_snip_owner||g_snip_requested)return false;
    wm_relative_release();wm_menu_close();wm_taskbar_close();wm_clipboard_close();
    g_desktop_workspace=next;g_alt_tab_count=0;g_alt_tab_index=-1;
    g_focused_win_id=-1;
    for(int s=g_window_count-1;s>=0;--s){
        auto* win=g_window_list[g_window_order[s]];
        if(wm_window_shown(win)){g_focused_win_id=win->id;break;}
    }
    if(fb)wm_dirty_add(0,fb->width-1,0,fb->height-1);
    g_needs_refresh=true;return true;
}
static inline void wm_raise_window(int idx) {
    TtyIrqGuard guard;
    if (idx < 0 || idx >= g_window_count) return;
    Window* win = g_window_list[idx];
    if(!win||!win->visible||!wm_switch_workspace(win->workspace))return;
    // A common picker suspends its owner's event loop. Returning via the
    // taskbar or switcher must not strand the keyboard in that inactive app.
    if(!win->is_system&&win->role!=WIN_ROLE_FILE_DIALOG){
        for(int z=g_window_count-1;z>=0;--z){
            int i=g_window_order[z];auto* dialog=g_window_list[i];
            if(wm_workspace_member(dialog)&&!dialog->is_system&&dialog->owner_pid==win->owner_pid&&
               dialog->role==WIN_ROLE_FILE_DIALOG){idx=i;win=dialog;break;}
        }
    }
    if (win && !win->minimized && g_focused_win_id == win->id &&
        g_window_order[g_window_count - 1] == idx) return;
    const int previous_focus=g_focused_win_id;
    if(win&&win->id!=previous_focus)wm_relative_release();
    const bool stats_visible=wm_desktop_stats_visible();
    if (win) { win->minimized=false;g_focused_win_id = win->id; }
    int old_pos = -1;
    for (int i = 0; i < g_window_count; i++) if (g_window_order[i] == idx) old_pos = i;
    if (old_pos != -1 && old_pos < g_window_count - 1) {
        for (int i = old_pos; i < g_window_count - 1; i++) g_window_order[i] = g_window_order[i+1];
        g_window_order[g_window_count - 1] = idx;
    }
    if(fb){
        if(wm_taskbar_popup_open()){
            wm_dirty_add(0,fb->width-1,0,fb->height-1);
        }else{
            wm_damage_window_full(win);
            for(int i=0;i<g_window_count;++i){
                const auto* previous=g_window_list[i];
                if(previous&&previous!=win&&previous->id==previous_focus){
                    wm_damage_window_title(previous);
                    break;
                }
            }
            if(stats_visible!=wm_desktop_stats_visible())
                wm_dirty_add(0,fb->width-1,0,59);
            wm_dirty_add(0,fb->width-1,fb->height-wm_effective_taskbar_h(),fb->height-1);
        }
    }
    g_needs_refresh = true;
}

static inline bool wm_is_in_title(int idx, int32_t mx, int32_t my) {
    if (idx < 0 || idx >= g_window_count) return false;
    Window* win = g_window_list[idx];
    WinRect r; wm_get_win_rect(win, &r);
    return (mx >= r.x1 && mx < r.x2 && my >= r.y1 && my < r.y1 + (int32_t)g_title_h);
}

static inline void wm_minimize_window(int idx) {
    if(idx<0||idx>=g_window_count)return;
    Window* win=g_window_list[idx];win->minimized=true;
    win->ghost_dragging=false;win->restore_drag_pending=false;win->resize_edges=0;
    if(g_focused_win_id==win->id){
        g_focused_win_id=-1;
        for(int s=g_window_count-1;s>=0;--s){auto* other=g_window_list[g_window_order[s]];
            if(other&&wm_window_shown(other)){g_focused_win_id=other->id;break;}}
    }
    g_dirty_min_x=0;g_dirty_min_y=0;g_dirty_max_x=fb->width-1;g_dirty_max_y=fb->height-1;g_needs_refresh=true;
}

static inline bool wm_is_in_close(int idx, int32_t mx, int32_t my) {
    if (idx < 0 || idx >= g_window_count) return false;
    Window* win = g_window_list[idx];
    WinRect r; wm_get_win_rect(win, &r);
    
    return window_control_hit(win->x,win->y-g_title_h,win->w,g_title_h,mx,my)==WINDOW_CLOSE;
}

static inline void wm_close_window(int idx) {
    if (idx < 0 || idx >= g_window_count) return;
    Window* win = g_window_list[idx];
    if (!win->is_system) {
        // Applications decide whether to exit, close one of several windows,
        // or ask the user to save. Keep the surface alive until they respond.
        win->close_pending = true;
        task_wake_console(win->owner_pid);
        return;
    }
    win->visible = false;
    ++g_resource_demand_generation; g_resources_requested=true;
    if (g_focused_win_id == win->id) {
        g_focused_win_id = -1;
        for (int s = g_window_count - 1; s >= 0; s--) {
            int o_idx = g_window_order[s];
            Window* w = g_window_list[o_idx];
            if (w && wm_window_shown(w)) {
                g_focused_win_id = w->id;
                break;
            }
        }
    }
    if (fb) {
        g_dirty_min_x = 0; g_dirty_max_x = fb->width - 1;
        g_dirty_min_y = 0; g_dirty_max_y = fb->height - 1;
    }
    g_needs_refresh = true;
}

static int g_next_win_id = 1;

static inline Window* wm_create_window(const char* title, int32_t x, int32_t y, int32_t w, int32_t h, bool closable, bool is_system = false, int type = WIN_TYPE_USER, pid_t owner = 0,bool hidden=false) {
    if (g_window_count >= MAX_WINDOWS) return nullptr;
    if (w < 32 || h < 32 || w > 3840 || h > 2160) return nullptr;
    
    Window* win = (Window*)kmalloc(sizeof(Window));
    if (!win) return nullptr;
    memset(win, 0, sizeof(Window));
    
    win->id = g_next_win_id++;
    uint32_t i = 0;
    while (title[i] && i < 63) { win->title[i] = title[i]; i++; }
    win->title[i] = '\0';
    
    win->x = x; win->y = y; win->w = w; win->h = h;
    win->closable = closable;
    win->visible = true;
    win->minimized=hidden;win->workspace=g_desktop_workspace;
    win->shadow_enabled = true;
    win->is_system = is_system;
    win->type = type;
    win->owner_pid = owner;
    if (!is_system && g_current_task && g_current_task->pid==owner)
        resources::copy(win->executable,sizeof(win->executable),g_current_task->executable);
    
    uint64_t buf_bytes = (uint64_t)w * h * 4;
    uint64_t pages = (buf_bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    win->canvas_width=w;win->canvas_height=h;win->min_w=160;win->min_h=100;
    if(is_system){win->native_resize=true;win->min_w=320;win->min_h=150;}
    win->buffer_pages = pages;
    
    if (!is_system) {
        // User windows: allocate contiguous physical pages so they can be mapped to user space
        uint64_t phys = alloc_phys_pages(pages);
        if (!phys) {
            kfree(win);
            return nullptr;
        }
        win->buffer_phys = phys;
        win->buffer = (uint32_t*)(HHDM + phys);
    } else {
        win->buffer_phys = 0;
        // System renderers retain this backing pointer across resizing.
        uint64_t capacity=(uint64_t)(fb->width>(uint32_t)w?fb->width:w)*(fb->height>(uint32_t)h?fb->height:h)*4;
        win->buffer = (uint32_t*)kmalloc(capacity);
        if (win->buffer) memset(win->buffer, 0, capacity);
    }
    win->buffer_pitch = w * 4;
    
    int idx = g_window_count;
    g_window_list[idx] = win;
    g_window_order[idx] = idx;
    g_window_count++;
    if(!is_system&&g_current_task&&g_current_task->pid==owner&&g_current_task->focus_first_window){
        g_current_task->focus_first_window=false;if(!hidden)wm_raise_window(idx);}
    ++g_resource_demand_generation; g_resources_requested=true;
    
    wm_damage_window_full(win);
    gpu_launch_window(owner,win->id);
    return win;
}

static inline Window* wm_find_window(int id) {
    for (int i = 0; i < g_window_count; i++)
        if (g_window_list[i] && g_window_list[i]->id == id) return g_window_list[i];
    return nullptr;
}

extern void tty_input(char c);
extern void term_write_string(char* s);

struct RetiredWindowSurface { uint64_t physical,pages; };
static RetiredWindowSurface g_retired_surfaces[64];
static unsigned g_retired_surface_count=0;
static Window* g_retired_windows=nullptr;
static void wm_release_publication(PublishedPixels& slot){
    if(!slot.allocation)return;
    if(g_gpu_retire_upload_hook)g_gpu_retire_upload_hook(slot.pixels);
    free_phys_pages((uint64_t)slot.allocation-HHDM,slot.capacity/PAGE_SIZE);
    slot={};
}
// Run only at the compositor's frame boundary: a preempted frame may still
// have a pointer into the previous surface, even on a single-core machine.
static void wm_collect_retired_surfaces() {
    TtyIrqGuard guard;
    ++g_compositor_frame;
    // Failed reset may leave a DMA read in flight. Pin retired client backing
    // as well as the quarantined destination until reboot, never recycle it.
    if(g_gpu_quarantine_sources)return;
    // Invalidate cached GGTT bindings before any backing pages can be reused,
    // including a new window reusing an identical pointer and allocation size.
    if(g_retired_surface_count || g_retired_windows)++g_gpu_surface_epoch;
    for(unsigned i=0;i<g_retired_surface_count;++i){
        if(g_gpu_retire_upload_hook)g_gpu_retire_upload_hook((void*)(HHDM+g_retired_surfaces[i].physical));
        free_phys_pages(g_retired_surfaces[i].physical,g_retired_surfaces[i].pages);
    }
    g_retired_surface_count=0;
    while(g_retired_windows){Window* win=g_retired_windows;g_retired_windows=win->retired_next;
        if(win->titlebar_cache){
            g_titlebar_cache_bytes-=win->titlebar_cache->capacity;
            kfree(win->titlebar_cache->pixels);kfree(win->titlebar_cache);
        }
        for(auto& slot:win->published)wm_release_publication(slot);
        if(g_gpu_retire_upload_hook)g_gpu_retire_upload_hook(win->buffer);
        if(win->buffer_phys)free_phys_pages(win->buffer_phys,win->buffer_pages);
        else kfree(win->buffer);kfree(win);}
    if(g_gpu_collect_uploads_hook)g_gpu_collect_uploads_hook();
}
static bool wm_enable_native_resize(Window* win,int minw,int minh) {
    if(!win||win->is_system||!g_current_task||win->owner_pid!=g_current_task->pid||minw<32||minh<32||
       minw>(int)fb->width||minh>(int)(fb->height-g_title_h-g_taskbar_h))return false;
    uint64_t width=fb->width>3840?3840:fb->width,height=fb->height>2160?2160:fb->height;
    if(width<(uint64_t)win->canvas_width)width=win->canvas_width;if(height<(uint64_t)win->canvas_height)height=win->canvas_height;
    uint64_t pages=(width*height*4+PAGE_SIZE-1)/PAGE_SIZE;
    if(pages>win->buffer_pages){
        if(g_retired_surface_count==64)return false;
        uint64_t physical=alloc_phys_pages(pages);if(!physical)return false;
        auto* pixels=(uint32_t*)(HHDM+physical);memset(pixels,0,pages*PAGE_SIZE);
        memcpy(pixels,win->buffer,(uint64_t)win->canvas_width*win->canvas_height*4);
        TtyIrqGuard guard;
        if(g_retired_surface_count==64){for(uint64_t p=0;p<pages;++p)free_phys_page(physical+p*PAGE_SIZE);return false;}
        for(uint64_t p=0;p<pages;++p){uint64_t va=win->user_va+p*PAGE_SIZE;
            map_page_in(g_current_task->cr3,va,physical+p*PAGE_SIZE,PRESENT|WRITABLE|USER);
            __asm__ volatile("invlpg (%0)"::"r"(va):"memory");}
        g_retired_surfaces[g_retired_surface_count++]={win->buffer_phys,win->buffer_pages};
        win->buffer_phys=physical;win->buffer_pages=pages;win->buffer=pixels;
    }
    win->native_resize=true;win->min_w=minw;win->min_h=minh;return true;
}
static void wm_commit_resize(Window* win) {
#if GPU_FRAME_DIAGNOSTICS
    if(win->resize_edges)win->last_size_action=Window::SizeAction::Edge;
#endif
    win->x=win->ghost_x;win->y=win->ghost_y;win->w=win->ghost_w;win->h=win->ghost_h;
    if(win->is_system){
        if(!win->maximized&&(win->type==WIN_TYPE_TERM||win->type==WIN_TYPE_LOG)){
            int width=win->w/8*8,height=win->h/10*10;
            if(win->resize_edges&RESIZE_LEFT)win->x+=win->w-width;
            if(win->resize_edges&RESIZE_TOP)win->y+=win->h-height;
            win->w=width;win->h=height;
        }
        win->canvas_width=win->w;win->canvas_height=win->h;win->buffer_pitch=win->w*4;
        memset(win->buffer,0,(uint64_t)win->w*win->h*4);
        if(win->type==WIN_TYPE_TERM){g_term_ox=win->x;g_term_oy=win->y;
            g_term_stride_pixels=win->w;g_term_max_cols=win->w/8;g_term_max_rows=win->h/10;
            if(g_term_max_cols>TERM_MATRIX_COLS)g_term_max_cols=TERM_MATRIX_COLS;
            if(g_term_scrolled_rows+g_term_max_rows>TERM_MATRIX_ROWS)g_term_scrolled_rows=TERM_MATRIX_ROWS-g_term_max_rows;
            if(term_x>=g_term_max_cols)term_x=g_term_max_cols-1;if(term_y>=g_term_max_rows)term_y=g_term_max_rows-1;
            term_sync_backbuffer();term_dirty_all();}
        else if(win->type==WIN_TYPE_LOG){g_log_win_cols=win->w/8;g_log_rows_visible=win->h/10;
            if(g_log_rows_visible>LOG_WIN_LINES)g_log_rows_visible=LOG_WIN_LINES;
            g_log_stride=win->w;g_log_win_backbuffer=win->buffer;log_last_rendered_scroll=-1;wm_log_render_to_buffer();}
        else if(win->type==WIN_TYPE_TEST)checker_render_surface(win->buffer,win->w,win->h,win->buffer_pitch);
    }else if(win->native_resize){wm_discard_pointer_events(win);win->resize_pending=true;task_wake_console(win->owner_pid);}
    win->resize_edges=0;win->chrome_drawn=false;
    g_dirty_min_x=0;g_dirty_min_y=0;g_dirty_max_x=fb->width-1;g_dirty_max_y=fb->height-1;g_needs_refresh=true;
}
static void wm_toggle_maximize(Window* win) {
    if(!win)return;
    if(win->fullscreen)return;
    ResizeRect target;
    if(win->maximized){target=win->restore_rect;win->maximized=false;}
    else {
        win->restore_rect={win->x,win->y,win->w,win->h};win->maximized=true;
        int width=fb->width>3840?3840:fb->width;
        int height=(int)fb->height-g_title_h-g_taskbar_h;if(height>2160)height=2160;
        target={0,(int)g_title_h,width,height};
    }
    win->ghost_dragging=false;win->restore_drag_pending=false;win->resize_edges=0;
    win->ghost_x=target.x;win->ghost_y=target.y;win->ghost_w=target.w;win->ghost_h=target.h;
    wm_commit_resize(win);
}
static bool wm_snap_window(Window* win,unsigned side){
    if(!win||win->fullscreen||!fb)return false;
    ResizeRect target{};
    if(!snap_rect(fb->width,fb->height,g_title_h,g_taskbar_h,win->min_w,win->min_h,side,target))return false;
    if(!win->snap_side)win->snap_restore=win->maximized?win->restore_rect:ResizeRect{win->x,win->y,win->w,win->h};
    win->maximized=false;win->snap_side=side;
    win->ghost_dragging=win->restore_drag_pending=false;win->resize_edges=0;
    win->ghost_x=target.x;win->ghost_y=target.y;win->ghost_w=target.w;win->ghost_h=target.h;
    wm_commit_resize(win);return true;
}
static void wm_restore_snap(Window* win){
    if(!win||!win->snap_side)return;
    auto target=win->snap_restore;win->snap_side=0;
    win->ghost_dragging=win->restore_drag_pending=false;win->resize_edges=0;
    win->ghost_x=target.x;win->ghost_y=target.y;win->ghost_w=target.w;win->ghost_h=target.h;
    wm_commit_resize(win);
}
static void wm_set_fullscreen(Window*win,bool enable){
    if(!win||win->fullscreen==enable)return;
    ResizeRect target;
    if(enable){
        win->fullscreen_restore={win->x,win->y,win->w,win->h};win->fullscreen_was_maximized=win->maximized;
        win->fullscreen=true;win->maximized=true;
        target={0,0,(int)(fb->width>3840?3840:fb->width),(int)(fb->height>2160?2160:fb->height)};
    }else{target=win->fullscreen_restore;win->fullscreen=false;win->fullscreen_hide_cursor=false;win->maximized=win->fullscreen_was_maximized;}
    win->ghost_dragging=win->restore_drag_pending=false;win->resize_edges=0;
    win->ghost_x=target.x;win->ghost_y=target.y;win->ghost_w=target.w;win->ghost_h=target.h;
    wm_commit_resize(win);
}
static void wm_event_coordinates(Window* win,int x,int y,WinEvent* event) {
    event->x=(int64_t)(x-win->x)*win->canvas_width/win->w;
    event->y=(int64_t)(y-win->y)*win->canvas_height/win->h;
}

static bool wm_task_switch_shortcut(char c,uint32_t mods,bool repeat,uint32_t usage);
static bool wm_shell_shortcut(char c,uint32_t mods,bool repeat,uint32_t usage){
    if(!fb||!g_desktop_ready)return false;
    if(wm_task_switch_shortcut(c,mods,repeat,usage))return true;
    if((mods==(WIN_MOD_GUI|WIN_MOD_CTRL)||mods==(WIN_MOD_GUI|WIN_MOD_SHIFT))&&(usage==0x4f||usage==0x50)){
        if(!repeat&&!g_mouse_buttons&&!g_snip_owner&&!g_snip_requested){
            TtyIrqGuard guard;
            unsigned next=usage==0x4f?(g_desktop_workspace+1)%g_workspace_count:
                (g_desktop_workspace+g_workspace_count-1)%g_workspace_count;
            if(mods&WIN_MOD_SHIFT){
                auto* win=wm_find_window(g_focused_win_id);
                if(!wm_workspace_member(win)||win->snip_overlay)return true;
                win->workspace=next;
            }
            wm_switch_workspace(next);
        }
        return true;
    }
    if(mods==WIN_MOD_GUI&&usage>=0x4f&&usage<=0x52){
        if(repeat||g_mouse_buttons||g_snip_owner||g_snip_requested)return true;
        TtyIrqGuard guard;
        wm_relative_release();wm_menu_close();wm_taskbar_close();wm_clipboard_close();
        auto* win=wm_find_window(g_focused_win_id);
        if(!wm_window_shown(win)||win->fullscreen||win->snip_overlay)return true;
        if(usage==0x4f||usage==0x50)wm_snap_window(win,usage==0x50?1:2);
        else if(usage==0x52){if(!win->maximized)wm_toggle_maximize(win);}
        else if(win->maximized)wm_toggle_maximize(win);
        else if(win->snap_side)wm_restore_snap(win);
        else for(int i=0;i<g_window_count;++i)if(g_window_list[i]==win){wm_minimize_window(i);break;}
        return true;
    }
    return false;
}
static bool (*g_desktop_shortcut_hook)(char,uint32_t,bool,uint32_t)=nullptr;
static bool wm_terminal_paste(Window* win,bool repeat=false){
    if(!win||!win->is_system||win->type!=WIN_TYPE_TERM||!tty_raw_mode||g_terminal_foreground_pid)return false;
    if(!repeat)tty_input(22);
    return true;
}
static void wm_clipboard_paste(int target){
    if(target!=g_focused_win_id)return;
    Window* win=wm_find_window(target);
    if(!win||!wm_window_shown(win))return;
    if(win->is_system){wm_terminal_paste(win);return;}
    WinEvent paste{};
    paste.type=WIN_EVENT_KEY_DOWN;
    paste.key='v';
    paste.mods=WIN_MOD_CTRL|WIN_MOD_TEXT_PASTE;
    wm_win_push_event(win,paste);
}
static inline void wm_dispatch_key(char c, uint32_t scancode, bool is_down, uint32_t mods,bool repeat=false) {
    g_kbd_modifiers = mods;
    if (!is_down) return;
    if(c==27&&g_snip_owner){
        Window* snip=wm_find_window(g_snip_owner);
        if(snip&&snip->minimized){WinEvent escape{};escape.type=WIN_EVENT_KEY_DOWN;escape.key=27;wm_win_push_event(snip,escape);return;}
    }
    // Escape is always an OS-level escape from pointer capture, even if the
    // application is busy. Continue delivery so it can also open its menu.
    if(c==27||(mods&WIN_MOD_GUI)||((mods&WIN_MOD_ALT)&&c=='\t'))wm_relative_release();
    if(g_desktop_shortcut_hook&&g_desktop_shortcut_hook(c,mods,repeat,scancode))return;
    if(wm_taskbar_escape(c,mods))return;
    if(wm_clipboard_key(c,scancode,mods,repeat))return;
    if (g_menu_open) {
        if (mods & (WIN_MOD_CTRL|WIN_MOD_ALT|WIN_MOD_GUI)) return;
        if(g_menu_power_open){
            if(c==27){wm_menu_show_power(false,true);return;}
            if(c==9||scancode==0x51||scancode==0x52){
                if(c==9)scancode=(mods&WIN_MOD_SHIFT)?0x52:0x51;
                int first=g_sleep_available?0:1;
                int next=g_menu_power_selected;
                if(next<first)next=scancode==0x51?first:2;
                else if(scancode==0x51)next=next==2?first:next+1;
                else next=next==first?2:next-1;
                g_menu_power_selected=next;
                wm_menu_dirty_rect();
            }
            return;
        }
        if(c=='\t'){
            int order[6],n=0;order[n++]=-1;order[n++]=MENU_ALL_APPS;
            if(wm_menu_list().count)order[n++]=MENU_APPS_FOCUS;
            if(wm_menu_home()&&wm_menu_recent_visible())order[n++]=MENU_RECENT_FOCUS;
            order[n++]=MENU_SETTINGS;order[n++]=MENU_POWER;
            int at=0;for(int i=0;i<n;++i)if(g_menu_footer_focus==order[i])at=i;
            g_menu_footer_focus=order[(at+n+((mods&WIN_MOD_SHIFT)?-1:1))%n];
            wm_menu_reset_caret();wm_menu_dirty_rect();return;
        }
        auto list=wm_menu_list();
        if(scancode>=0x4f&&scancode<=0x52){
            if(g_menu_footer_focus==MENU_RECENT_FOCUS&&wm_menu_home()){
                int n=wm_menu_recent_visible();if(n)g_menu_recent_selected=(g_menu_recent_selected+n+(scancode==0x50||scancode==0x52?-1:1))%n;
                wm_menu_dirty_rect();return;
            }
            int step=wm_menu_home()?wm_start_panel().columns:1;
            int delta=scancode==0x4f?1:scancode==0x50?-1:scancode==0x51?step:-step;
            wm_menu_select(g_menu_footer_focus==MENU_APPS_FOCUS?g_menu_selected+delta:list.clamped());
            return;
        }
        if(scancode==0x4b){wm_menu_scroll(-list.rows);return;}
        if(scancode==0x4e){wm_menu_scroll(list.rows);return;}
        if(scancode==0x4a){wm_menu_scroll(-list.limit());return;}
        if(scancode==0x4d){wm_menu_scroll(list.limit());return;}
        if(g_menu_footer_focus!=-1){
            if(c==27){wm_menu_focus_search();return;}
            if(c>=' '&&c<='~')g_menu_footer_focus=-1;
            else if(c!='\b')return;
        }
        unsigned length=resources::length(g_menu_query);
        if (c==27) {
            if (!length) { wm_menu_close(); return; }
            *g_menu_query=0;
        } else if (c=='\b' && length) {
            g_menu_query[length-1]=0;
        } else if (c>=' ' && c<='~' && length+1<sizeof(g_menu_query)) {
            g_menu_query[length]=c;
            g_menu_query[length+1]=0;
        } else return;
        wm_menu_query_changed();
        return;
    }
    Window* focused = wm_find_window(g_focused_win_id);
    if(focused&&focused->fullscreen&&!focused->snip_overlay&&c==27)wm_set_fullscreen(focused,false);
    if(focused&&focused->is_system&&focused->type==WIN_TYPE_TERM&&tty_raw_mode&&
        !g_terminal_foreground_pid&&(mods&WIN_MOD_CTRL)&&!(mods&(WIN_MOD_ALT|WIN_MOD_GUI))){
        if(c=='v'||c=='V'){wm_terminal_paste(focused,repeat);return;}
        if((mods&WIN_MOD_SHIFT)&&(c=='c'||c=='C')){if(!repeat)tty_input(3);return;}
    }
    if (focused && focused->is_system && focused->type==WIN_TYPE_TERM &&
        (mods & WIN_MOD_CTRL) && (c == 'c' || c == 'C' || c == 3)) {
        task_request_interrupt(g_terminal_foreground_pid);
        return; // consume the chord, including repeats after the process exits
    }

    // Focus-based routing
    if (!focused) {
        // Nothing selected / Desktop has focus: don't route to any window
        return;
    }

    if (focused->is_system && focused->type == WIN_TYPE_TERM) {
        if (c) tty_input(c);
        return;
    }

    if (focused->is_system && focused->type == WIN_TYPE_LOG) {
        if (c == 'j') wm_log_scroll(1);
        else if (c == 'k') wm_log_scroll(-1);
        return;
    }

    // Focused is a GUI / User window!
    WinEvent ev;
    ev.type = WIN_EVENT_KEY_DOWN;
    ev.x = 0;
    ev.y = 0;
    // Non-text HID usages must not masquerade as printable ASCII in editors.
    ev.key = c ? (uint32_t)(uint8_t)c : scancode==0x4a?WIN_KEY_HOME:
        scancode==0x4d?WIN_KEY_END:scancode==0x4c?WIN_KEY_DELETE:0x2000u+scancode;
    ev.mods = mods;
    ev.delta = 0;
    wm_win_push_event(focused, ev);
}

#include "popup_cache.h"
#include "taskbar.h"

static bool wm_taskbar_popup_open(){return g_taskbar_popup!=0;}
static bool wm_fullscreen_active(){
    Window*w=wm_find_window(g_focused_win_id);
    return w&&w->fullscreen&&wm_window_shown(w)&&!g_menu_open&&!g_clipboard_open&&!g_taskbar_popup;
}
static uint32_t wm_effective_taskbar_h(){return wm_fullscreen_active()?0:g_taskbar_h;}

// Called at catalog publication. Only the shell and window decorations use
// catalog assets. The old menu bounds were already damaged before the swap.
static void wm_damage_catalog_ui(const resources::Catalog* previous){
    if(g_menu_open)wm_menu_dirty_rect();
    if(g_taskbar_popup)wm_taskbar_damage(false);
    wm_dirty_add(0,fb->width-1,fb->height-wm_effective_taskbar_h(),fb->height-1);
    for(int i=0;i<g_window_count;++i){
        const auto* win=g_window_list[i];
        if(!win||!wm_window_shown(win))continue;
        const auto& before=wm_window_icons(win,previous).title;
        const auto& after=wm_window_icons(win).title;
        if(before.pixels!=after.pixels||before.width!=after.width||before.height!=after.height)
            wm_damage_window_title(win);
    }
    g_needs_refresh=true;
}

// Translucent clients keep underlying animation exposed. Their title bars
// remain opaque; ghost outlines are overlays and never count as occluders.
static inline void wm_visible_client(Window* win, VisibleRegion* region) {
    region->count = 0;
    if (!win || !wm_window_shown(win) || !win->buffer || !fb) return;
    int32_t width = (int32_t)fb->width;
    int32_t height = fb->height > g_taskbar_h ? (int32_t)(fb->height-wm_effective_taskbar_h()) : 0;
    VisibleRect client = visibility_clip(win->x,win->y,win->w,win->h,0,width,height);
    if (!visibility_valid(client)) return;
    region->rects[region->count++] = client;
    bool above = false;
    for (int s = 0; s < g_window_count; ++s) {
        Window* other = g_window_list[g_window_order[s]];
        if (other == win) { above = true; continue; }
        if (!above || !other || !wm_window_shown(other) || !other->buffer) continue;
        // Layers above overlapping glass can cover samples that still affect
        // a visible neighbor in the blur kernel.
        if(other->backdrop_blur && visibility_valid(visibility_intersect(client,
                visibility_clip(other->x,other->y,other->w,other->h,0,width,height))))return;
        VisibleRect cover = visibility_clip(other->x,other->y,other->w,other->h,
                                             (int32_t)g_title_h,width,height);
        if(other->premultiplied && cover.y2>other->y)cover.y2=other->y;
        if (!visibility_subtract(region,cover)) {
            region->count = 1; region->rects[0] = client;
            return; // Conservative fallback for pathological fragmentation.
        }
        if (!region->count) return;
    }
}

// Use the same stacking snapshot as the animation and composition planners.
static bool wm_glass_needs_backdrop(Window* win){
    if(!win->backdrop_blur)return false;
    VisibleRegion visible{};
    wm_visible_client(win,&visible);
    return visible.count!=0;
}

// Retain the text while covered. Rebuild the backing once when exposed,
// before this frame takes its damage snapshot.
static void wm_flush_log_updates(){
    if(!g_log_redraw_pending)return;
    TtyIrqGuard guard;
    VisibleRegion exposed{};
    wm_visible_client(g_win_log,&exposed);
    if(!exposed.count)return;
    wm_log_render_to_buffer();
    g_log_redraw_pending=false;
    for(unsigned i=0;i<exposed.count;++i){
        auto r=exposed.rects[i];
        wm_dirty_add(r.x1,r.x2-1,r.y1,r.y2-1);
    }
    g_needs_refresh=true;
}

static bool wm_client_rect_exposed(Window* win,int x,int y,int w,int h) {
    VisibleRegion region{};wm_visible_client(win,&region);
    VisibleRect target{x,y,x+w,y+h};
    for(unsigned i=0;i<region.count;++i)
        if(visibility_valid(visibility_intersect(region.rects[i],target)))return true;
    return false;
}

static uint64_t g_rain_render_count = 0;
static uint64_t g_rain_damage_pixels = 0;
static bool g_rain_surface_current = false;
static bool g_rain_row_current = false;

// Keep a complete backing surface whenever exposed, but only request repaint
// for pixels people can see. The compositor remains independent of client type.
static inline void wm_rain_render(Window* win, const VisibleRegion& region,bool retained=false) {
    if (!win || !win->buffer || !region.count) return;
    uint64_t t0 = rdtsc_val();
    // A native software scene can sample the same row for every visible
    // scanline. Avoid writing and then reading a full intermediate surface.
    g_rain_row_current=(!GPU_COMPOSE||nvidia::damage::active)&&win->w==win->canvas_width&&win->h==win->canvas_height;
    g_rain_surface_current = !g_gpu_compose_hook&&!g_rain_row_current;
    if(g_rain_row_current)
        rainbow_render_surface(win->buffer,win->canvas_width,1,win->buffer_pitch,rain_scroll,g_rainbow_wide);
    if (g_rain_surface_current)
        rainbow_render_surface(win->buffer, (uint32_t)win->w, (uint32_t)win->h, win->buffer_pitch, rain_scroll, g_rainbow_wide);
    g_client_render_ticks = rdtsc_val() - t0;
    ++g_rain_render_count;
    if(retained)return; // A later single batch updates only exposed client pixels.
    if (!win->chrome_drawn) {
        wm_surface_damage_all(win);
        return;
    }
    if(g_gpu_compose_hook){
        VisibleRect bounds;
        if(gpu_animation_damage_bounds(region,&bounds)){
            wm_dirty_add(bounds.x1,bounds.x2-1,bounds.y1,bounds.y2-1);
            g_rain_damage_pixels+=(uint64_t)(bounds.x2-bounds.x1)*(bounds.y2-bounds.y1);
            return;
        }
    }
    for (unsigned i = 0; i < region.count; ++i) {
        VisibleRect r = region.rects[i];
        wm_dirty_add(r.x1,r.x2-1,r.y1,r.y2-1);
        g_rain_damage_pixels += (uint64_t)(r.x2-r.x1)*(r.y2-r.y1);
    }
}

// Visual Test as a CLIENT: draws its checkerboard once, then it is just another surface. If the surface
// allocation failed the compositor's direct-draw branch still handles it.
static inline void wm_test_render(Window* win) {
    if (!win || !win->buffer) return;
    checker_render_surface(win->buffer, (uint32_t)win->w, (uint32_t)win->h, win->buffer_pitch);
    wm_surface_damage_all(win);
}

static inline void wm_destroy_window(int id) {
    TtyIrqGuard guard;
    bool restore_owner=g_focused_win_id==id;
    wm_desktop_close(id);
    g_file_exchange.close(id);
    if (g_focused_win_id == id) {
        g_focused_win_id = -1;
        for (int s = g_window_count - 1; s >= 0; s--) {
            int o_idx = g_window_order[s];
            Window* w = g_window_list[o_idx];
            if (w && wm_window_shown(w) && w->id != id) {
                g_focused_win_id = w->id;
                break;
            }
        }
    }

    int idx = -1;
    for (int i = 0; i < g_window_count; i++) {
        if (g_window_list[i] && g_window_list[i]->id == id) {
            idx = i;
            break;
        }
    }
    if (idx == -1) return;
    
    Window* win = g_window_list[idx];
    // A compositor frame may have been preempted while holding this window.
    // Retire both metadata and backing until that frame has finished.
    if(win==g_win_log){g_win_log=nullptr;g_log_win_backbuffer=nullptr;}
    win->visible=false;win->retired_next=g_retired_windows;g_retired_windows=win;
    g_window_list[idx] = nullptr;
    
    for (int i = idx; i < g_window_count - 1; i++) g_window_list[i] = g_window_list[i+1];
    g_window_list[g_window_count - 1] = nullptr;
    
    int order_idx = -1;
    for (int i = 0; i < g_window_count; i++) if (g_window_order[i] == idx) order_idx = i;
    if (order_idx != -1) {
        for (int i = order_idx; i < g_window_count - 1; i++) g_window_order[i] = g_window_order[i+1];
        for (int i = 0; i < g_window_count - 1; i++) if (g_window_order[i] > idx) g_window_order[i]--;
    }
    g_window_count--;
    if(restore_owner&&win->role==WIN_ROLE_FILE_DIALOG){
        for(int z=g_window_count-1;z>=0;--z){
            int i=g_window_order[z];auto* owner=g_window_list[i];
            if(wm_window_shown(owner)&&!owner->is_system&&owner->owner_pid==win->owner_pid){
                wm_raise_window(i);break;
            }
        }
    }
    ++g_resource_demand_generation; g_resources_requested=true;
    
    if (fb) {
        g_dirty_min_x = 0; g_dirty_max_x = fb->width - 1;
        g_dirty_min_y = 0; g_dirty_max_y = fb->height - 1;
    }
    g_needs_refresh = true;
}

static inline void wm_destroy_task_windows(pid_t pid) {
    if (pid == 0) return;
    for (int i = 0; i < g_window_count; i++) {
        Window* win = g_window_list[i];
        if (win && !win->is_system && win->owner_pid == pid) {
            wm_destroy_window(win->id);
            i--;
        }
    }
}

// =============================================================================
//  wm_overlay_update — called on EVERY mouse event (no compositor involved)
//
//  Total pixel cost: ~12x20 cursor + 4x thin outline strips ≈ a few hundred px.
//  This is the entire cursor rendering budget, regardless of window size.
// =============================================================================
volatile bool g_vram_lock = false;
#include "desktop_service.h"

// =============================================================================
//  wm_overlay_update_unlocked
// =============================================================================
static inline void wm_overlay_present_unlocked(const OverlayFrame& frame,bool scene_changed=false) {
    if(!fb||!g_master_backbuffer)return;
    if(g_gpu_present_hook && g_desktop_ready){
        if(!scene_changed && !g_gpu_present_pending && gpu_overlay_equal(frame,g_presented_overlay))return;
        if(!g_gpu_present_hook(frame,wm_cursor_sprite(frame.cursor))){
            g_gpu_present_hook=nullptr;g_gpu_present_pending=false;
            g_dirty_min_x=0;g_dirty_min_y=0;g_dirty_max_x=fb->width-1;g_dirty_max_y=fb->height-1;
            g_needs_refresh=true;
            return;
        }
        g_gpu_present_pending=false;
        g_presented_overlay.badge=frame.badge;g_presented_overlay.cursor=frame.cursor;g_presented_overlay.count=frame.count;
        g_presented_overlay.selection=frame.selection;
        for(unsigned i=0;i<frame.count;++i)g_presented_overlay.outlines[i]=frame.outlines[i];
        return;
    }
    wm_desktop_capture_frame();
    OverlayTarget target{(uint8_t*)fb->address,g_master_backbuffer,(int)fb->width,(int)fb->height,(int)fb->pitch,nvidia::damage::mark};
    overlay_render_transition(target,g_presented_overlay,frame,wm_cursor_sprite(frame.cursor),scene_changed);
    // Remember exactly what these writes presented, never re-read live windows
    // here: input can change them between a scene snapshot and its final blit.
    g_presented_overlay.badge=frame.badge;g_presented_overlay.cursor=frame.cursor;
    g_presented_overlay.selection=frame.selection;
    g_presented_overlay.count=frame.count;
    for(unsigned i=0;i<frame.count;++i)g_presented_overlay.outlines[i]=frame.outlines[i];
    vram_fence();
    gpu_menu_present(rdtsc_val(),false);
}
static inline void wm_overlay_update_unlocked(int32_t x,int32_t y,uint8_t buttons) {
    OverlayFrame frame;wm_capture_overlay(&frame,{x,y,wm_cursor_edges(x,y),buttons});
    wm_overlay_present_unlocked(frame);
}
static inline void wm_overlay_update(int32_t new_cx, int32_t new_cy, uint8_t mb) {
    while (__sync_lock_test_and_set(&g_vram_lock, 1)) { __asm__ volatile("pause"); }
    wm_overlay_update_unlocked(new_cx, new_cy, mb);
    __sync_lock_release(&g_vram_lock);
}


// =============================================================================
//  wm_init
// =============================================================================
static inline void wm_init() {
    g_window_count = 0;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        g_window_list[i] = nullptr;
        g_window_order[i] = 0;
    }

    uint32_t sn = fb->height;
    uint32_t sd = 1080;

    g_taskbar_h = (sn * 60) / sd;
    g_title_h   = (sn * 42) / sd;
    g_border    = (sn * 3) / sd;
    g_pad       = (sn * 3) / sd;
    
    g_font_scale_100 = (sn >= 2160) ? 200 : (sn >= 1440) ? 150 : 100;
    
    if (g_taskbar_h < 30) g_taskbar_h = 30;
    if (g_title_h < 20)   g_title_h = 20;
    if (g_border < 1)     g_border = 1;
    if (g_pad < 1)        g_pad = 1;
    
    wm_set_start_style(g_start_style);
    g_wbtn_w = (sn * 186) / sd;
    if (g_wbtn_w < 110) g_wbtn_w = 110;

    uint32_t desired_test_w = (sn * 800) / sd;
    uint32_t desired_test_h = (sn * 600) / sd;

    g_term_max_cols = desired_test_w / 8;
    g_term_max_rows = desired_test_h / 10;
    if (g_term_max_cols < 40) g_term_max_cols = 40;
    if (g_term_max_rows < 15) g_term_max_rows = 15;

    test_w = g_term_max_cols * 8;
    test_h = g_term_max_rows * 10;
    rain_w = test_w;
    rain_h = test_h;

    g_log_win_cols = g_term_max_cols;
    g_log_rows_visible = g_term_max_rows;

    wm_win_w = test_w;
    wm_win_h = test_h + g_title_h;
    
    wm_win_x = (fb->width > test_w) ? (fb->width - test_w) / 2 : 0;
    wm_win_y = (fb->height > (test_h + g_title_h + g_taskbar_h)) ? (fb->height - (test_h + g_title_h + g_taskbar_h)) / 2 : 0;

    int32_t term_x = (int32_t)wm_win_x;
    int32_t term_y = (int32_t)wm_win_y + (int32_t)g_title_h;

    // Synchronize legacy globals used by terminal.h and framebufferstuff.h
    g_term_ox = term_x;
    g_term_oy = term_y;
    // g_term_max_cols/rows already set above

    // Create initial windows using the unified surface API
    // The initial terminal is launched through the userspace console host.
    g_win_test = wm_create_window("Visual Test", (int32_t)wm_win_x + 50, (int32_t)wm_win_y + 50 + (int32_t)g_title_h, (int32_t)test_w, (int32_t)test_h, true, true, WIN_TYPE_TEST);
    wm_test_render(g_win_test);
    g_win_rain = wm_create_window("Rainbow Animation", (int32_t)wm_win_x + 100, (int32_t)wm_win_y + 100 + (int32_t)g_title_h, (int32_t)test_w, (int32_t)test_h, true, true, WIN_TYPE_RAIN);
    g_win_log = wm_create_window("Boot Log", (int32_t)wm_win_x + 150, (int32_t)wm_win_y + 150 + (int32_t)g_title_h, (int32_t)test_w, (int32_t)test_h, true, true, WIN_TYPE_LOG);


    for (int i = 0; i < 360; i++) {
        g_rainbow_lut[i] = wm_rainbow_color(i * 2);
    }
    for (int j = 0; j < 720; j++) g_rainbow_wide[j] = g_rainbow_lut[j / 2];

    // Boot selects the disk wallpaper before the compositor's first frame.
    // Generate the procedural fallback only if that attempt fails.

    term_dirty_all();
}

// =============================================================================
//  wm_compose_dirty — CURSOR-FREE compositor
//
//  Builds the static scene into master_backbuffer and blits to VRAM.
//  Called by the 60Hz loop ONLY when scene content actually changes
//  (terminal text, scroll, window position committed after drag).
//  The cursor is NOT drawn here; wm_overlay_reapply() handles it after.
// =============================================================================
// Static region to backup pixels under overlays for inclusive staging
static uint32_t g_overlay_backup[256]; 

// Removed old fixed-window helpers


// Composes and flips ONE dirty rect. Returns true if it also ran the cursor/ghost-outline overlay.
// With present=false, prepare the backbuffer only (boot's first desktop frame).
// When several rects are composed in one frame the caller passes do_overlay=true only for the LAST one:
// each completed blit presents/tracks its own snapshot; the final call reports completion.
static unsigned wm_menu_power_state(){
    return (g_menu_power_open?1u:0u)|(g_menu_footer_focus==MENU_POWER?2u:0u)|(g_sleep_available?4u:0u)|
           (g_menu_footer_focus==MENU_SETTINGS?32u:0u)|
           ((unsigned)(g_menu_power_selected+1)<<3)|((unsigned)g_sleep_block<<6);
}
static uint64_t wm_menu_pixel_key(int px,int py,int pw,int ph,int hover,int first,
                                  uint64_t query_revision,bool caret_visible,unsigned power_state){
    uint64_t key=1469598103934665603ULL;
    auto hash=[&](uint64_t value){key=(key^value)*1099511628211ULL;};
    hash(fb->width);hash(fb->height);hash(fb->pitch);
    hash((uint32_t)px);hash((uint32_t)py);hash(pw);hash(ph);
    hash((uint32_t)hover);hash(g_font_scale_100);hash(g_decoration_epoch);hash(first);hash(query_revision);hash(caret_visible);hash(power_state);
    hash(g_menu_all_apps);hash(g_menu_footer_focus);hash(g_menu_selected);hash(g_menu_recent_selected);hash(g_menu_recent_revision);
    return key;
}
static uint64_t wm_menu_pixel_key(){
    int px,py,pw,ph;wm_menu_geom(&px,&py,&pw,&ph);
    return wm_menu_pixel_key(px,py,pw,ph,wm_menu_hit_test(g_mouse_x,g_mouse_y),
                            wm_menu_list().clamped(),g_menu_query_revision,
                            g_menu_caret_visible&&!g_menu_power_open&&g_menu_footer_focus==-1,wm_menu_power_state());
}
// top_c/bot_c are the gradient endpoints; edge_c is the 1px border;
// shine=true draws a bright highlight row on top (glass effect).
static void wm_draw_button(uint32_t min_y,uint32_t max_y,int32_t bx, int32_t by, int32_t bw, int32_t bh,
                    uint32_t top_c, uint32_t bot_c,
                    uint32_t edge_c, bool shine,int32_t clip_left=0,int32_t clip_right=INT32_MAX) {
    int32_t left=bx>clip_left?bx:clip_left;if(left<0)left=0;
    int32_t right=bx+bw<clip_right?bx+bw:clip_right;
    if(right>(int32_t)fb->width)right=fb->width;
    if(left>=right)return;
    for (int32_t y = by; y < by + bh; y++) {
        if (y < (int32_t)min_y || y > (int32_t)max_y) continue;
        if (y < 0 || (uint32_t)y >= fb->height) continue;
        uint32_t* drow = (uint32_t*)(g_master_backbuffer + (uint64_t)y * fb->pitch);
        uint32_t t = (uint32_t)(y - by) * 255 / (bh > 1 ? (uint32_t)(bh - 1) : 1u);
        uint8_t rr  = (uint8_t)(((top_c>>16)&0xFF) + (int32_t)(((int32_t)((bot_c>>16)&0xFF)-(int32_t)((top_c>>16)&0xFF))*(int32_t)t/255));
        uint8_t gg  = (uint8_t)(((top_c>> 8)&0xFF) + (int32_t)(((int32_t)((bot_c>> 8)&0xFF)-(int32_t)((top_c>> 8)&0xFF))*(int32_t)t/255));
        uint8_t bb  = (uint8_t)(((top_c    )&0xFF) + (int32_t)(((int32_t)((bot_c    )&0xFF)-(int32_t)((top_c    )&0xFF))*(int32_t)t/255));
        uint32_t row_clr = 0xFF000000 | ((uint32_t)rr<<16) | ((uint32_t)gg<<8) | bb;
        if (shine && y == by) row_clr = 0xFFAABBEE;  // top shine row

        memset_32(drow+left,row_clr,right-left);

        // Left/right 1px edges
        if(bx>=left&&bx<right)drow[bx]=edge_c;
        if(bx+bw-1>=left&&bx+bw-1<right)drow[bx+bw-1]=edge_c;
    }
    // Top / bottom edge lines
    for(int32_t px=left;px<right;++px){
        auto edge_px = [&](int32_t ey, uint32_t ec) {
            if (ey < (int32_t)min_y || ey > (int32_t)max_y) return;
            if (ey < 0 || (uint32_t)ey >= fb->height) return;
            ((uint32_t*)(g_master_backbuffer + (uint64_t)ey * fb->pitch))[px] = ec;
        };
        edge_px(by,        edge_c);
        edge_px(by + bh - 1, 0xFF101828);
    }
}

// Use the same face for the workspace selector, app groups and overflow.
static void wm_bar_face(FlyoutRect r,int min_y,int max_y,bool active,bool hover=false){
    if(g_taskbar_style==TASKBAR_CLASSIC){
        wm_draw_button(min_y,max_y,r.x,r.y,r.w,r.h,
            active?0xff3d4d80:hover?0xff303955:0xff23283d,
            active?0xff28366a:hover?0xff23283d:0xff181c30,
            active?0xff5568b0:hover?0xff465475:0xff2c3258,active);
        return;
    }
    auto paint=[&](int x,int y,int w,int h,uint32_t ink){
        int left=flyout_max(x,g_ui_clip_left),right=flyout_min(x+w,g_ui_clip_right);
        if(right<=left)return;
        for(int row=flyout_max(y,flyout_max(min_y,g_ui_clip_top));
            row<y+h&&row<=max_y&&row<g_ui_clip_bottom;++row)
            memset_32((uint32_t*)(g_master_backbuffer+(uint64_t)row*fb->pitch)+left,ink,right-left);
    };
    uint32_t fill=active?0xff394564:hover?0xff303b55:0xff272f43;
    wm_shell_control(r,flyout_max(4,r.h/5),active?0xff625e89:fill,fill,min_y,max_y,paint);
    if(active){
        int width=flyout_min(r.w/2,r.h);
        paint(r.x+(r.w-width)/2,r.y+r.h-2,width,2,0xffc2afff);
    }
}
static void wm_draw_start_button(uint32_t min_y,uint32_t max_y) {
    auto button=wm_start_button_rect();
    int width=button.x2-button.x1, height=button.y2-button.y1;
    if (!visibility_valid(button)) return;
    bool open=g_menu_open;
    bool hover=wm_start_button_hit(g_mouse_x,g_mouse_y);
    auto style=g_start_style;
    bool compact=style==START_ICON_ONLY;
    auto colors=start_button_colors(style,open,hover);
    if(g_taskbar_style==TASKBAR_SOFT&&style!=START_BLUE){
        wm_bar_face({button.x1,button.y1,width,height},min_y,max_y,open,hover);
    }else if (compact) {
        int radius=height/5;
        for (int y=0;y<height;++y) {
            int row=button.y1+y;
            if (row<(int)min_y || row>(int)max_y || row<0 || row>=(int)fb->height) continue;
            auto* pixels=(uint32_t*)(g_master_backbuffer+(uint64_t)row*fb->pitch);
            for (int x=0;x<width && button.x1+x<(int)fb->width;++x) {
                unsigned coverage=0;
                for(int sy=1;sy<4;sy+=2)for(int sx=1;sx<4;sx+=2){
                    int dx=radius*4-x*4-sx;
                    if(dx<0)dx=x*4+sx-(width-radius)*4;
                    if(dx<0)dx=0;
                    int dy=radius*4-y*4-sy;
                    if(dy<0)dy=y*4+sy-(height-radius)*4;
                    if(dy<0)dy=0;
                    if(dx*dx+dy*dy<=radius*radius*16)++coverage;
                }
                auto& pixel=pixels[button.x1+x];
                if(coverage)pixel=ui_font_blend(pixel,colors.top,(uint8_t)(coverage*255/4));
            }
        }
    } else {
        wm_draw_button(min_y,max_y,button.x1,button.y1,width,height,
                       colors.top,colors.bottom,colors.edge,style==START_BLUE);
    }

    const char* label="START";
    int label_width=wm_text_width(label,g_font_scale_100);
    int label_height=wm_text_height(g_font_scale_100);
    auto content=start_button_content(style,width,height,label_width,label_height,wm_menu_scale(10,5));
    int label_x=button.x1+content.label_x;
    int icon_size=content.logo_size;
    int left=button.x1+content.logo_x;
    int icon_y=button.y1+content.logo_y;
    if (icon_size>=12 && height>=icon_size) {
        static uint8_t mask[5][32][32];
        static int cached_size=0;
        unsigned layer=0;
        wiz_icon_layers<WyzarLogoPoint>([&](const auto& outline,uint32_t color){
            auto& coverage=mask[layer++];
            if (cached_size!=icon_size) {
                for (int y=0;y<icon_size;++y) for (int x=0;x<icon_size;++x) {
                    unsigned hits=0;
                    for(int sy=1;sy<4;sy+=2)for(int sx=1;sx<4;sx+=2)
                        hits+=wyzar_logo_contains(outline,(x*4+sx)*32,(y*4+sy)*32,icon_size*4);
                    coverage[y][x]=(uint8_t)(hits*255/4);
                }
            }
            for (int y=0;y<icon_size;++y) {
                int row=icon_y+y;
                if (row<(int)min_y || row>(int)max_y || row<0 || row>=(int)fb->height) continue;
                auto* pixels=(uint32_t*)(g_master_backbuffer+(uint64_t)row*fb->pitch);
                for (int x=0;x<icon_size && left+x<(int)fb->width;++x)
                    if (coverage[y][x]) pixels[left+x]=ui_font_blend(pixels[left+x],color,coverage[y][x]);
            }
        });
        cached_size=icon_size;
    }
    if (!compact && label_x>=button.x1+4 && label_height<=height)
        wm_draw_string(label_x,button.y1+content.label_y,label,colors.ink,
                       g_font_scale_100,button.x2-label_x-4);
}
// A separate count keeps grouped windows visible even when their title is
// shortened. Return the title's right edge so text cannot run into the badge.
static int32_t wm_draw_instance_badge(int count,bool active,int32_t x,int32_t y,
                                     int32_t width,int32_t height,int32_t content_left,
                                     uint32_t min_y,uint32_t max_y) {
    int32_t title_right=x+width-8;
    if(count<2)return title_right;
    char number[24];to_str(count,number);
    const UiFont* font=wm_ui_font(g_font_scale_100*80/100);
    if((int32_t)font->height+6>height)font=ui_font_for_pixels(12);
    int32_t h=font->height+4,w=ui_text_width(font,number)+12;
    if(w<h)w=h;
    int32_t bx=x+width-w-6,by=y+(height-h)/2;
    if(bx<content_left+6||h>height-2)return title_right;
    uint32_t fill=active?0xff665282:0xff39344f;
    uint32_t ink=active?0xffeeebfa:0xffc6b3f3;
    // Sample the capsule at four subpixel positions for clean rounded ends.
    int radius=h/2;
    for(int py=0;py<h;++py){
        int row=by+py;
        if(row<(int)min_y||row>(int)max_y||row<g_ui_clip_top||row>=g_ui_clip_bottom||row<0||row>=(int)fb->height)continue;
        auto* pixels=(uint32_t*)(g_master_backbuffer+(uint64_t)row*fb->pitch);
        for(int px=0;px<w;++px){
            int column=bx+px;
            if(column<g_ui_clip_left||column>=g_ui_clip_right||column<0||column>=(int)fb->width)continue;
            unsigned coverage=0;
            for(int sy=1;sy<4;sy+=2)for(int sx=1;sx<4;sx+=2){
                int ax=px*4+sx,ay=py*4+sy,dx=0,dy=0;
                if(ax<radius*4)dx=radius*4-ax;else if(ax>(w-radius)*4)dx=ax-(w-radius)*4;
                if(ay<radius*4)dy=radius*4-ay;else if(ay>(h-radius)*4)dy=ay-(h-radius)*4;
                if(dx*dx+dy*dy<=radius*radius*16)++coverage;
            }
            if(coverage)pixels[column]=ui_font_blend(pixels[column],fill,(uint8_t)(coverage*255/4));
        }
    }
    int32_t top=(int32_t)min_y>g_ui_clip_top?(int32_t)min_y:g_ui_clip_top;
    int32_t bottom=(int32_t)max_y+1<g_ui_clip_bottom?(int32_t)max_y+1:g_ui_clip_bottom;
    ui_text_draw((uint32_t*)g_master_backbuffer,fb->width,fb->height,fb->pitch/4,font,
                 bx+(w-ui_text_width(font,number))/2,by+(h-font->height)/2,number,ink,
                 bx>g_ui_clip_left?bx:g_ui_clip_left,top,
                 bx+w<g_ui_clip_right?bx+w:g_ui_clip_right,bottom);
    return bx-6;
}
// Stage 2.8: Start menu popup (topmost scene layer, below the cursor overlay)
static void wm_draw_start_menu(uint32_t min_y,uint32_t max_y,bool cache_only=false) {
    if(!g_menu_open||!fb)return;
    ResourceRead resources;
    auto l=wm_start_panel();auto panel=l.panel;int px=panel.x,py=panel.y,pw=panel.w,ph=panel.h;
    auto dp=[&](int v){return l.px(v);};
    unsigned label=l.scale,small=(unsigned)flyout_max(40,l.scale*83/100);
    int hover,focus,selected,recent_selected,recent_indices[2]={-1,-1};
    StartMenuList list;
    char query[sizeof(g_menu_query)];
    uint64_t query_revision;
    bool caret_visible,home;
    unsigned power_state;
    {
        TtyIrqGuard guard;
        hover=wm_menu_hit_test(g_mouse_x,g_mouse_y);list=wm_menu_list();home=wm_menu_home();
        resources::copy(query,sizeof(query),g_menu_query);
        query_revision=g_menu_query_revision;focus=g_menu_footer_focus;selected=g_menu_selected;
        recent_selected=g_menu_recent_selected;
        if(home){recent_indices[0]=wm_menu_recent_index(0);recent_indices[1]=wm_menu_recent_index(1);}
        power_state=wm_menu_power_state();caret_visible=g_menu_caret_visible&&focus==-1&&!(power_state&1);
    }
    GpuPerfTimer menu_timer(g_gpu_perf.menu_ticks);
    auto render_menu=[&](){
        auto rect=[&](int x,int y,int w,int h,uint32_t color){
            if(w<=0||h<=0)return;
            for(int yy=y;yy<y+h;++yy){
                if(yy<(int)min_y||yy>(int)max_y||yy<g_ui_clip_top||yy>=g_ui_clip_bottom||yy<0||yy>=(int)fb->height)continue;
                int left=flyout_max(x,g_ui_clip_left),right=flyout_min(x+w,g_ui_clip_right);
                left=flyout_max(0,left);right=flyout_min(right,fb->width);
                if(right>left)memset_32((uint32_t*)(g_master_backbuffer+(uint64_t)yy*fb->pitch)+left,color,right-left);
            }
        };
        auto frame=[&](FlyoutRect r,int rad,uint32_t edge,uint32_t fill){
            wm_shell_control(r,rad,edge,fill,min_y,max_y,rect);
        };
        auto round=[&](FlyoutRect r,int rad,uint32_t color){frame(r,rad,color,color);};
        auto text=[&](int x,int y,const char* value,uint32_t color,unsigned scale,int width){
            int h=wm_text_height(scale);
            if(y+h>(int)min_y&&y<=(int)max_y&&width>0)wm_draw_string(x,y,value,color,scale,width);
        };
        auto center=[&](FlyoutRect r,const char* value,uint32_t color,unsigned scale){
            int w=flyout_min(r.w,wm_text_width(value,scale));
            text(r.x+(r.w-w)/2,r.y+(r.h-(int)wm_text_height(scale))/2,value,color,scale,w);
        };
        auto glyph=[&](int x,int y,uint32_t ink,unsigned alpha){
            if(!alpha||x<g_ui_clip_left||x>=g_ui_clip_right||y<g_ui_clip_top||y>=g_ui_clip_bottom||
                x<0||x>=(int)fb->width||y<(int)min_y||y>(int)max_y||y<0||y>=(int)fb->height)return;
            auto* pixel=(uint32_t*)(g_master_backbuffer+(uint64_t)y*fb->pitch)+x;
            *pixel=ui_font_blend(*pixel,ink,(uint8_t)(alpha*255/16));
        };
        auto app_icon=[&](const resources::Entry& entry,int x,int y,int size){
            if(entry.icons.menu.pixels){
                const Image& icon=entry.icons.menu;
                wm_draw_icon(icon,x+(size-(int)icon.width)/2,y+(size-(int)icon.height)/2,
                    flyout_max(x,g_ui_clip_left),flyout_max(y,min_y),flyout_min(x+size,g_ui_clip_right),flyout_min(y+size,max_y+1));
            }else{
                // Neutral application icon while its real catalog icon loads.
                frame({x,y,size,size},dp(5),0xff52617e,0xff344158);
                char initial[2]={entry.app.name[0]?entry.app.name[0]:'?',0};
                center({x,y,size,size},initial,0xfff0f1ff,label);
            }
        };
        rect(px,py,pw,ph,0xff1b202f);rect(px,py,pw,1,0xff596988);
        rect(px,py,1,ph,0xff39445c);rect(px+pw-1,py,1,ph,0xff39445c);
        auto search=l.search();
        frame(search,dp(9),focus==-1?0xffb5a7ec:hover==MENU_SEARCH?0xff7286ac:0xff485570,0xff222b3d);
        // Draw a native search magnifier without depending on an icon asset.
        int search_icon=dp(20),sx=search.x+dp(12),sy=search.y+(search.h-search_icon)/2;
        for(int y=0;y<search_icon;++y)for(int x=0;x<search_icon;++x){
            glyph(sx+x,sy+y,focus==-1?0xffd1c8ff:0xffadbad6,start_search_coverage(x,y,search_icon));
        }
        int search_x=search.x+dp(40),search_w=search.w-dp(56);
        const char* shown=query;
        while(*shown&&wm_text_width(shown,label)>search_w-text_caret_width-2)++shown;
        int search_y=search.y+(search.h-(int)wm_text_height(label))/2;
        text(search_x,search_y,*query?shown:"Search apps",*query?0xffeef1ff:0xffb0bed8,label,search_w);
        if(caret_visible){
            int x=search_x+(*query?wm_text_width(shown,label)+1:0);
            rect(x,search_y,text_caret_width,wm_text_height(label),text_caret_color);
        }

        auto toggle=l.switch_view();
        char heading[64],count[40],tail[16];
        resources::copy(heading,sizeof(heading),*query?"Search results":home?"Pinned apps":"All apps");
        if(list.count>list.rows){
            to_str(list.clamped()+1,count);resources::append(count,sizeof(count),"-");
            to_str(list.clamped()+list.rows,tail);resources::append(count,sizeof(count),tail);
            resources::append(count,sizeof(count)," / ");to_str(list.count,tail);resources::append(count,sizeof(count),tail);
            int count_w=wm_text_width(count,small),count_x=l.page(-1).x-dp(9)-count_w;
            text(count_x,toggle.y+(toggle.h-(int)wm_text_height(small))/2,count,0xffa9b6d0,small,count_w);
        }else{
            to_str(list.count,count);
            resources::append(heading,sizeof(heading)," (");
            resources::append(heading,sizeof(heading),count);
            resources::append(heading,sizeof(heading),")");
        }
        int heading_end=list.count>list.rows?l.page(-1).x-dp(100):toggle.x-dp(10);
        text(px+dp(19),toggle.y+(toggle.h-(int)wm_text_height(label))/2,heading,0xfff3f4ff,label,heading_end-px-dp(19));
        frame(toggle,dp(6),focus==MENU_ALL_APPS?0xffc7b6ff:hover==MENU_ALL_APPS?0xff788ab0:0xff505e7b,
            hover==MENU_ALL_APPS?0xff384865:0xff2a354c);
        auto chevron=[&](FlyoutRect r,bool next,uint32_t ink){
            int size=flyout_min(dp(18),flyout_min(r.w,r.h));
            int left=r.x+(r.w-size)/2,top=r.y+(r.h-size)/2;
            for(int y=0;y<size;++y)for(int x=0;x<size;++x)
                glyph(left+x,top+y,ink,start_menu_chevron_coverage(next,x,y,size));
        };
        if(*query)center(toggle,"Clear search",0xffedf0ff,small);
        else{
            const char* caption=home?"All apps":"Back";
            int slot=dp(18),gap=dp(4),width=wm_text_width(caption,small);
            int left=toggle.x+(toggle.w-width-slot-gap)/2;
            center({left+(home?0:slot+gap),toggle.y,width,toggle.h},caption,0xffedf0ff,small);
            chevron({left+(home?width+gap:0),toggle.y,slot,toggle.h},home,0xffd7dfff);
        }
        int directions[]={-1,1};if(list.count>list.rows)for(int dir:directions){
            auto r=l.page(dir);int action=dir<0?MENU_PREVIOUS:MENU_NEXT;
            bool enabled=dir<0?list.clamped()>0:list.clamped()<list.limit();
            frame(r,dp(5),enabled?0xff505e7b:0xff303a4e,hover==action?0xff3d5075:0xff273147);
            chevron(r,dir>0,enabled?0xffe5eaff:0xff6d7896);
        }
        if(!list.count)text(px+dp(19),py+dp(125),*query?"No matching apps":home?"No pinned apps. Open All apps.":"No installed apps",
            0xffaebbd5,label,pw-dp(38));
        for(int row=0;row<list.rows;++row){
            int ordinal=list.item(row);
            int index=home?resources::start_home_index(g_resources_catalog,ordinal):
                resources::start_list_index(g_resources_catalog,ordinal,query,true);
            if(index<0||index>=g_menu_app_count)continue;
            const auto& entry=g_resources_catalog->apps[index];
            auto r=home?l.grid(row):l.list(row);
            bool active=(focus==MENU_APPS_FOCUS&&selected==ordinal)||(*query&&focus==-1&&ordinal==list.clamped()),hov=hover==index;
            if(active||hov)frame(r,dp(7),active?0xffc6b5ff:0xff61779f,active?0xff3a4567:0xff2f3b54);
            uint32_t ink=entry.app.available?0xffe9ebfa:0xff8490ae;
            int isz=dp(32);
            if(home){
                app_icon(entry,r.x+(r.w-isz)/2,r.y+dp(8),isz);
                center({r.x+dp(5),r.y+dp(44),r.w-dp(10),dp(20)},entry.app.name,ink,small);
                if(!entry.app.available)center({r.x+dp(4),r.y+dp(57),r.w-dp(8),dp(12)},"Unavailable",0xff8e98af,flyout_max(40,small*75/100));
            }else{
                app_icon(entry,r.x+dp(9),r.y+(r.h-isz)/2,isz);
                int x=r.x+dp(50),room=r.w-dp(65);
                const char* tag=!entry.app.available?"Unavailable":resources::user_pinned(entry.app)?"Pinned":nullptr;
                if(tag){int w=wm_text_width(tag,small);text(r.x+r.w-dp(12)-w,r.y+(r.h-(int)wm_text_height(small))/2,tag,0xffa9b6d0,small,w);room-=w+dp(12);}
                text(x,r.y+(r.h-(int)wm_text_height(label))/2,entry.app.name,ink,label,room);
            }
        }
        if(!home&&list.count>list.rows){
            int top=l.list(0).y,track=l.list(list.rows-1).y+l.list(list.rows-1).h-top;
            int thumb=flyout_max(dp(16),track*list.rows/list.count);
            int offset=(track-thumb)*list.clamped()/list.limit();
            round({px+pw-dp(9),top,dp(3),track},dp(1),0xff303b50);
            round({px+pw-dp(9),top+offset,dp(3),thumb},dp(1),0xff8797bd);
        }
        if(home){
            int y=l.recent_top();
            rect(px+dp(18),y-dp(6),pw-dp(36),1,0xff303b50);
            text(px+dp(19),y,"Recently opened",0xfff3f4ff,label,pw-dp(36));
            if(recent_indices[0]<0){
                text(px+dp(19),y+dp(34),"No recent apps",0xffa9b6d0,small,pw-dp(38));
            }else for(int i=0;i<2;++i){
                if(recent_indices[i]<0)continue;
                auto r=l.recent(i);const auto& entry=g_resources_catalog->apps[recent_indices[i]];
                bool active=focus==MENU_RECENT_FOCUS&&recent_selected==i,hov=hover==MENU_RECENT_BASE-i;
                if(active||hov)round(r,dp(6),active?0xff394564:0xff2f3b53);
                int isz=dp(32);app_icon(entry,r.x+dp(8),r.y+(r.h-isz)/2,isz);
                text(r.x+dp(48),r.y+(r.h-(int)wm_text_height(label))/2,entry.app.name,0xffeef0ff,label,r.w-dp(58));
            }
        }
        auto footer=l.footer_top();
        if(footer>(int)max_y&&!(power_state&1))return;
        rect(px+1,footer,pw-2,ph-(footer-py)-1,0xff242d40);
        rect(px+1,footer,pw-2,1,0xff414e69);
        auto power=start_visible(l.power());
        auto icon=[&](int action,int ix,int iy,int size,uint32_t ink){
            for(int y=0;y<size;++y)for(int x=0;x<size;++x){
                unsigned alpha=action==MENU_SETTINGS?settings_icon_coverage(x,y,size):
                    action==MENU_SLEEP?sleep_icon_coverage(x,y,size):power_icon_coverage(action!=MENU_RESTART,x,y,size);
                glyph(ix+x,iy+y,ink,alpha);
            }
        };
        int icon_size=dp(22);
        auto footer_button=[&](FlyoutRect r,int action,const char* title,bool on){
            frame(r,dp(7),on?0xffb6a6ee:0xff44516b,on?0xff374562:0xff2a3449);
            icon(action,r.x+dp(10),r.y+(r.h-icon_size)/2,icon_size,0xffeef0ff);
            text(r.x+dp(39),r.y+(r.h-(int)wm_text_height(label))/2,title,0xffe8ebfa,label,r.w-dp(45));
        };
        footer_button(l.settings(),MENU_SETTINGS,"Settings",hover==MENU_SETTINGS||(power_state&32));
        footer_button(l.power(),MENU_POWER,"Power",hover==MENU_POWER||(power_state&3));
        if(power_state&1){
            auto block=(power_state&4)?SleepBlock::None:static_cast<SleepBlock>(power_state>>6);
            auto p=wm_power_panel(power,pw,block);int row_h=wm_power_row_height();
            int selection=(int)((power_state>>3)&3)-1;const char* labels[]={"Sleep","Shut down","Restart"};
            FlyoutRect r{p.x1,p.y1,p.x2-p.x1,p.y2-p.y1};
            frame(r,dp(7),0xff64779b,0xff222c40);
            for(int row=0;row<3;++row){
                int y=p.y1+6+row*row_h;
                bool enabled=row!=0||(power_state&4);
                if(enabled&&(selection==row||hover==menu_power_actions[row]))round({p.x1+5,y,p.x2-p.x1-10,row_h-1},dp(4),0xff374965);
                uint32_t ink=enabled?0xffe6e8ff:0xff919ab6;
                icon(menu_power_actions[row],p.x1+12,y+(row_h-icon_size)/2,icon_size,ink);
                int x=p.x1+wm_power_label_offset();
                text(x,y+(row_h-(int)wm_text_height(label))/2,labels[row],ink,label,p.x2-x-10);
                if(!enabled){
                    const char* reason=wm_sleep_block_label(block);
                    int room=p.x2-12-(p.x1+wm_sleep_reason_offset());
                    int w=flyout_min(room,wm_text_width(reason,small));
                    if(w>0)text(p.x2-12-w,y+(row_h-(int)wm_text_height(small))/2,reason,ink,small,w);
                }
            }
        }
    };
    // Absolute screen coordinates are shared with the existing text/icon
    // renderers. A reusable WB scratch surface keeps cache construction
    // independent of the WC scanout that will receive the finished menu.
    auto& cache=g_menu_pixel_cache;
    uint64_t bytes=(uint64_t)fb->pitch*fb->height;
    uint64_t current=wm_menu_pixel_key(px,py,pw,ph,hover,list.clamped(),query_revision,caret_visible,power_state);
    if(!cache.pixels || cache.capacity<bytes){
        if(cache_only)return;
        render_menu();
        ++g_gpu_perf.menu_renders;
    }else{
        if(cache.key!=current){
            cache.popup_key=0;
#if GPU_FRAME_DIAGNOSTICS
            GpuCpuPhaseTimer cost(gpu_phase_cost(GpuFrameTimeline::MenuBuild),wm_trace_cpu_cycles);
#endif
            uint64_t build_started=rdtsc_val();
            auto* menu_trace=gpu_menu_open_trace();
            if(menu_trace && !menu_trace->cache_start)menu_trace->cache_start=build_started;
            auto* destination=g_master_backbuffer;
            uint32_t saved_min=min_y,saved_max=max_y;
            int left=g_ui_clip_left,right=g_ui_clip_right,top=g_ui_clip_top,bottom=g_ui_clip_bottom;
            g_master_backbuffer=cache.pixels;
            const auto layout=wm_menu_pixel_key(px,py,pw,ph,-1,list.clamped(),query_revision,false,power_state);
            StartMenuRepair repair{};
            bool partial=cache.key&&cache.layout==layout&&!(power_state&1);
            if(partial&&cache.hover!=hover){
                int hits[]={cache.hover,hover};
                for(int hit:hits){
                    if(hit==-1)continue;
                    FlyoutRect r{};
                    if(!wm_menu_item_rect(hit,r)){partial=false;break;}
                    repair.add(r.y,r.y+r.h);
                }
            }
            if(partial&&cache.caret!=caret_visible){auto r=l.search();repair.add(r.y,r.y+r.h);}
            partial=partial&&repair.count>0;
            if(!partial){repair.count=0;repair.add(py,py+ph);}
            g_ui_clip_left=px;g_ui_clip_right=px+pw;
            for(unsigned i=0;i<repair.count;++i){
                auto band=repair.bands[i];
                min_y=band.top<0?0:band.top;
                max_y=band.bottom-1;
                if(max_y>=fb->height)max_y=fb->height-1;
                g_ui_clip_top=min_y;g_ui_clip_bottom=max_y+1;
                render_menu();
            }
            cache.layout=layout;cache.hover=hover;cache.caret=caret_visible;
            if(nvidia::damage::active)nvidia::damage::work.menu=partial?1:2;
            if(menu_trace){
                menu_trace->cache_done=rdtsc_val();
                menu_trace->build_ticks+=menu_trace->cache_done-build_started;
            }
            g_master_backbuffer=destination;min_y=saved_min;max_y=saved_max;
            g_ui_clip_left=left;g_ui_clip_right=right;g_ui_clip_top=top;g_ui_clip_bottom=bottom;
            cache.key=current;++g_gpu_perf.menu_renders;
        }else ++g_gpu_perf.menu_reuses;
        if(cache_only)return;
        int left=px<0?0:px,right=px+pw;
        if(right>(int)fb->width)right=fb->width;
        if(left<g_ui_clip_left)left=g_ui_clip_left;
        if(right>g_ui_clip_right)right=g_ui_clip_right;
        int top=py>(int)min_y?py:min_y,bottom=py+ph;
        if(bottom>(int)max_y+1)bottom=max_y+1;
        for(int y=top;y<bottom && right>left;++y){
            uint64_t offset=(uint64_t)y*fb->pitch+left*4;
            memcpy_vram_sse_headless(g_master_backbuffer+offset,cache.pixels+offset,(right-left)*4);
        }
    }
}

static void wm_clipboard_paint_popup(int min_y,int max_y){
    if(min_y<g_ui_clip_top)min_y=g_ui_clip_top;
    if(max_y>=g_ui_clip_bottom)max_y=g_ui_clip_bottom-1;
    int min_x=g_ui_clip_left,max_x=g_ui_clip_right-1;
    auto rect=[&](int x,int y,int w,int h,uint32_t color){
        int left=flyout_max(x,min_x),right=flyout_min(x+w,max_x+1);
        if(right<=left)return;
        for(int py=flyout_max(y,min_y);py<y+h&&py<=max_y;++py)
            memset_32((uint32_t*)(g_master_backbuffer+(uint64_t)py*fb->pitch)+left,color,right-left);
    };
    auto fill_box=[&](int x,int y,int w,int h,int radius,uint32_t color){
        wm_shell_control({x,y,w,h},radius,color,color,min_y,max_y,rect);
    };
    if(g_clipboard_open){
        auto panel=wm_clipboard_panel();
        int x=panel.x,y=panel.y,w=panel.w;
        if((int)min_x<x+w&&(int)max_x>=x&&(int)min_y<y+panel.h&&(int)max_y>=y){
            ClipboardPreview previews[CLIPBOARD_VISIBLE_ROWS];
            int count=0,total,first,selected;
            ClipboardHit hover;
            bool can_pin;
            int card_x=x+CLIPBOARD_PAD,card_w=panel.card_right()-card_x;
            int preview_width=panel.action_left()-card_x-18;
            const UiFont* font=wm_ui_font();
            {
                TtyIrqGuard guard;
                total=g_text_clipboard.history_size();first=g_clipboard_first;
                selected=g_clipboard_selected-first;
                hover=wm_clipboard_hit(g_mouse_x,g_mouse_y);
                can_pin=g_text_clipboard.pinned_count()<TextClipboard::pin_limit;
                for(int i=first;i<total&&count<panel.rows;++i){
                    wm_clipboard_preview(g_text_clipboard.history(i),previews[count++],font,preview_width);
                }
            }
            rect(x,y,w,panel.h,0xff1b202f);
            rect(x,y,w,1,0xff52617c);
            rect(card_x,y+CLIPBOARD_HEADER,w-2*CLIPBOARD_PAD,1,0xff333c50);
            int line=font->height;
            wm_draw_string(x+16,y+(CLIPBOARD_HEADER-line)/2,w<300?"Clipboard":"Clipboard history",
                           0xfff5f5ff,100,count?panel.clear_left()-x-20:w-32);
            if(count){
                const char* clear="Clear unpinned";
                fill_box(panel.clear_left(),y+6,CLIPBOARD_CLEAR_WIDTH,CLIPBOARD_HEADER-12,6,0xff2a3449);
                wm_draw_string(panel.clear_left()+(CLIPBOARD_CLEAR_WIDTH-wm_text_width(clear,85))/2,
                               y+(CLIPBOARD_HEADER-(int)wm_text_height(85))/2,clear,0xffe6e9ff,85,CLIPBOARD_CLEAR_WIDTH-8);
            }
            int card_h=CLIPBOARD_ROW-CLIPBOARD_GAP;
            const char* hint="Enter to paste     P to pin     Del to remove";
            if(!count)wm_draw_string(card_x+10,panel.list_top()+(card_h-line)/2,"Nothing copied yet",0xffb9c5ee,100,card_w-20);
            for(int i=0;i<count;++i){
                int top=panel.list_top()+i*CLIPBOARD_ROW;
                bool active=i==selected,pointed=first+i==hover.index;
                uint32_t fill=active?0xff343e60:pointed?0xff2d364d:0xff232a3c;
                fill_box(card_x,top,card_w,card_h,7,fill);
                if(active)fill_box(card_x,top+12,3,card_h-24,1,0xffb6a6ee);
                const auto& preview=previews[i];
                int text_y=top+(card_h-(preview.lines[1][0]?2*line+3:line))/2;
                wm_draw_string(card_x+10,text_y,preview.lines[0],0xffeeeeff,100,preview_width);
                if(preview.lines[1][0])wm_draw_string(card_x+10,text_y+line+3,preview.lines[1],0xffeeeeff,100,preview_width);
                auto action=[&](int action_y,ClipboardIcon icon,uint32_t button_fill,uint32_t ink){
                    int ax=panel.action_left(),ay=top+action_y;
                    if(button_fill!=fill)fill_box(ax,ay,CLIPBOARD_ACTION_WIDTH,CLIPBOARD_ACTION_HEIGHT,5,button_fill);
                    constexpr int size=19;
                    static uint8_t masks[3][size][size]{};
                    static bool rasterized[3]{};
                    unsigned index=(unsigned)icon;
                    auto& mask=masks[index];
                    if(!rasterized[index]){
                        for(int row=0;row<size;++row)for(int col=0;col<size;++col)
                            mask[row][col]=(clipboard_icon_coverage(icon,col,row,size)*255+8)/16;
                        rasterized[index]=true;
                    }
                    int ix=ax+(CLIPBOARD_ACTION_WIDTH-size)/2,iy=ay+(CLIPBOARD_ACTION_HEIGHT-size)/2;
                    for(int row=0;row<size;++row){
                        int yy=iy+row;
                        if(yy<min_y||yy>max_y||yy<0||yy>=(int)fb->height)continue;
                        auto* pixels=(uint32_t*)(g_master_backbuffer+(uint64_t)yy*fb->pitch)+ix;
                        for(int col=0;col<size;++col){
                            int xx=ix+col;
                            if(xx>=g_ui_clip_left&&xx<g_ui_clip_right&&xx>=0&&xx<(int)fb->width&&mask[row][col])
                                pixels[col]=ui_font_blend(pixels[col],ink,mask[row][col]);
                        }
                    }
                };
                bool pin_enabled=preview.pinned||can_pin;
                bool pin_hover=pointed&&hover.action==ClipboardAction::Pin;
                bool delete_hover=pointed&&hover.action==ClipboardAction::Delete;
                bool pin_highlight=preview.pinned||(pin_hover&&pin_enabled);
                action(CLIPBOARD_PIN_TOP,preview.pinned?ClipboardIcon::Pinned:ClipboardIcon::Pin,
                       pin_highlight?0xff475980:fill,
                       pin_enabled?0xffe4ebff:0xff9098ae);
                action(CLIPBOARD_DELETE_TOP,ClipboardIcon::Delete,delete_hover?0xff59364a:fill,
                       delete_hover?0xffffc7d8:0xffdedff0);
                if(pin_hover)hint=preview.pinned?"Unpin entry":can_pin?"Pin entry":"Pin limit reached";
                if(delete_hover)hint="Delete entry";
            }
            if(total>panel.rows){
                int track=panel.rows*CLIPBOARD_ROW-CLIPBOARD_GAP,thumb=track*panel.rows/total;
                int rail_x=panel.card_right()+4,rail_y=panel.list_top();
                int offset=(track-thumb)*first/(total-panel.rows);
                rect(rail_x,rail_y,3,track,0xff293148);
                rect(rail_x,rail_y+offset,3,thumb,0xff7b8cb7);
            }
            if(count)wm_draw_string(card_x,y+panel.h-(CLIPBOARD_FOOTER+(int)wm_text_height(85))/2,
                                    hint,0xffa9b6d0,85,w-24);
        }
    }
}

static void wm_clipboard_render_popup(int min_y,int max_y){
    if(!g_clipboard_open)return;
    auto panel=wm_clipboard_panel();
    uint64_t key=1469598103934665603ULL;
    auto hash=[&](uint64_t value){key=(key^value)*1099511628211ULL;};
    hash(g_clipboard_popup_revision);hash(panel.x);hash(panel.y);hash(panel.w);hash(panel.h);
    hash(fb->pitch);hash(fb->height);hash(g_decoration_epoch);hash(g_font_scale_100);
    hash(g_clipboard_selected);hash(g_clipboard_first);
    auto hover=wm_clipboard_hit(g_mouse_x,g_mouse_y);hash(hover.index);hash((unsigned)hover.action);
    hash(g_text_clipboard.history_size());
    for(unsigned i=0;i<g_text_clipboard.history_size();++i){
        const auto& entry=g_text_clipboard.history(i);
        hash(entry.hash);hash(entry.length);hash(entry.pinned);
    }
    wm_render_cached_popup({panel.x,panel.y,panel.x+panel.w,panel.y+panel.h},key,2,min_y,max_y,
        g_clipboard_popup_renders,g_clipboard_popup_reuses,wm_clipboard_paint_popup);
}
// Every opaque shell popup supplies bounds and a painter to the same retained
// foreground path. Content changes affect its cache, not animation eligibility.
static TaskbarPopup wm_shell_popup_panel(){
    if(g_clipboard_open){
        auto panel=wm_clipboard_panel();TaskbarPopup result{};
        result.x=panel.x;result.y=panel.y;result.w=panel.w;result.h=panel.h;result.count=1;
        return result;
    }
    return g_taskbar_popup?wm_taskbar_panel(wm_taskbar_snapshot()):TaskbarPopup{};
}
static void wm_render_shell_popup(int min_y,int max_y){
    if(g_clipboard_open)wm_clipboard_render_popup(min_y,max_y);
    else wm_taskbar_render_popup(min_y,max_y);
}
static bool wm_retained_menu_ready(){
#if GPU_RETAINED_MENU
    return fb&&g_menu_open&&!g_clipboard_open&&!g_taskbar_popup&&g_menu_pixel_cache.pixels&&
        g_menu_pixel_cache.capacity>=(uint64_t)fb->pitch*fb->height&&
        g_menu_pixel_cache.key==wm_menu_pixel_key();
#else
    return false;
#endif
}
static uint64_t g_scene_compose_count=0,g_scene_compose_pixels=0;
static uint64_t g_scene_occluded_windows=0;
static GpuScenePlan g_retained_animation_plan{};
struct RetainedAnimationLayer {GpuSceneClient client;bool shadow;int id;};
static RetainedAnimationLayer g_retained_animation_layers[MAX_WINDOWS];
static unsigned g_retained_animation_layer_count=0;
static uint64_t g_retained_animation_layout=0;
static bool g_retained_animation_alpha=false;
static uint64_t g_retained_animation_opaque_pixels=0;
#if GPU_ALPHA_REPAIR_BATCH && GPU_OPAQUE_RETAIN
static VisibleRect g_top_alpha_opaque[GpuOpaqueCoverage::capacity];
static unsigned g_top_alpha_opaque_count=0;
#endif
static uint64_t g_retained_menu_key=0;
static VisibleRect g_retained_menu_panel{};
static bool g_retained_scene_invalidated=false;
static uint64_t g_retained_popup_layout=0;
static uint64_t wm_retained_popup_layout(){
    if(!g_taskbar_popup&&!g_clipboard_open)return 0;
    auto panel=wm_shell_popup_panel();
    uint64_t value=1469598103934665603ULL;
    auto hash=[&](uint64_t part){value=(value^part)*1099511628211ULL;};
    hash(g_clipboard_open);hash(g_taskbar_popup);hash(g_taskbar_group_id);hash(g_taskbar_anchor);
    hash(panel.x);hash(panel.y);hash(panel.w);hash(panel.h);hash(panel.count);
    return value;
}
static uint64_t wm_retained_animation_layout(){
    uint64_t value=1469598103934665603ULL;
    auto hash=[&](uint64_t part){value=(value^part)*1099511628211ULL;};
    hash(g_menu_open);hash(g_clipboard_open);hash(g_taskbar_popup);hash(g_start_style);hash(g_taskbar_style);
    hash(wm_retained_popup_layout());
#if GPU_RETAINED_MENU
    if(g_menu_open){int x,y,w,h;wm_menu_geom(&x,&y,&w,&h);hash(x);hash(y);hash(w);hash(h);
        hash(g_decoration_epoch);hash(g_font_scale_100);hash(wm_menu_list().clamped());hash(g_menu_query_revision);}
#endif
    hash(g_title_h);hash(wm_effective_taskbar_h());hash(fb->width);hash(fb->height);
    for(int s=0;s<g_window_count;++s){
        const auto* win=g_window_list[g_window_order[s]];
        if(!win){hash(0);continue;}
        hash(win->id);hash(wm_window_shown(win));hash(win->minimized);hash(win->workspace);
        hash((uint32_t)win->x);hash((uint32_t)win->y);hash(win->w);hash(win->h);
        hash(win->backdrop_blur);hash(win->premultiplied);hash(win->shadow_enabled);hash(win->maximized);
    }
    return value;
}
// The retained plan cuts out exactly the two opaque backgrounds drawn below.
struct DesktopHud {
    char ram_msg[64]{},cpu_msg[HUD_MSG_CAP]{};
    uint32_t cpu_color=0;
    VisibleRect ram{},cpu{};
};
static DesktopHud g_desktop_hud;
static void wm_sample_desktop_hud(){
    if(!g_hud_sample_due)return;
    g_hud_sample_due=false;
    auto& [ram_msg,cpu_msg,cpu_color,ram,cpu]=g_desktop_hud;
    {
        uint64_t total_mb = get_total_ram_count() / (1024 * 1024);
        uint64_t mapped_mb = get_mapped_ram_count() / (1024 * 1024);
        char m_str[16];
        char t_str[16];

        to_str(mapped_mb, m_str);
        to_str(total_mb, t_str);

        char* d = ram_msg;
        const char* p;
        p = "RAM: "; while(*p) *d++ = *p++;
        p = m_str;   while(*p) *d++ = *p++;
        p = " MiB / "; while(*p) *d++ = *p++;
        p = t_str;   while(*p) *d++ = *p++;
        p = " MiB";   while(*p) *d++ = *p++;
        *d = '\0';

    }
    {
        // Keep the same text and alignment across partial redraws until the
        // compositor damages the complete HUD for its next sample.
        static uint32_t g_task_count = 0;
        static uint64_t last_count_tick = 0;
        if (g_tick_count > last_count_tick + 500) { // Update tasks every 500ms
            last_count_tick = g_tick_count;
            uint32_t count = 0;
            extern Task* g_task_list;
            if (g_task_list) {
                Task* t = g_task_list;
                do {
                    count++;
                    t = t->next;
                } while (t != g_task_list);
            }
            g_task_count = count;
        }

        // ── CPU usage via TSC idle measurement ───────────────────────────────
        static CpuUsageSample usage;

        uint64_t now_tsc;
        __asm__ volatile("rdtsc; shl $32, %%rdx; or %%rdx, %%rax" : "=a"(now_tsc) :: "rdx");

        // This renderer may run on the AP; the existing HUD still describes
        // Core 0. Its halt interval can close before Core 0 obtains the gate.
        usage.update(now_tsc,__atomic_load_n(&g_bsp_cpu.idle_cycles,__ATOMIC_RELAXED),tsc_hz);
        uint32_t g_cpu_usage_pct=usage.percent;

        // ── Extended Topology core count (Level 0xB) ────────────────────────
        static uint32_t g_vthr = 0, g_cores = 0;
        if (g_vthr == 0) {
            uint32_t eax, ebx, ecx, edx;
            __asm__ volatile("cpuid" : "=a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx) : "a"(0), "c"(0));
            uint32_t max_leaf = eax;
            bool got_topo = false;
            if (max_leaf >= 0xB) {
                __asm__ volatile("cpuid" : "=a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx) : "a"(0xB), "c"(0));
                uint32_t th_p_core = ebx & 0xFFFF;
                __asm__ volatile("cpuid" : "=a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx) : "a"(0xB), "c"(1));
                uint32_t tot_log = ebx & 0xFFFF;
                if (tot_log > 0 && th_p_core > 0) {
                    g_vthr = tot_log; g_cores = tot_log / th_p_core;
                    got_topo = true;
                }
            }
            if (!got_topo) {
                __asm__ volatile("cpuid" : "=a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx) : "a"(1), "c"(0));
                g_vthr = (ebx >> 16) & 0xFF; if (g_vthr == 0) g_vthr = 1;
                g_cores = g_vthr;
            }
        }

        // ── Task states & Frame time ──────────────────────────────────────────────
        char states_buf[160];
        char* sp = states_buf;
        *sp++ = ' '; *sp++ = '|'; *sp++ = ' ';
        if (g_task_list) {
            Task* t = g_task_list;
            int limit = 4;
            do {
                to_str(t->pid, sp); while(*sp) sp++; // append PID
                *sp++ = ':';
                if (t->state == TaskState::READY) *sp++ = 'R';
                else if (t->state == TaskState::BLOCKED) *sp++ = 'B';
                else if (t->state == TaskState::DEAD) *sp++ = 'D';
                else if (t->state == TaskState::RUNNING) *sp++ = 'H';
                else *sp++ = '?';
                *sp++ = ' ';
                t = t->next;
            } while (t != g_task_list && --limit > 0);
        }

        *sp++ = '|'; *sp++ = ' '; *sp++ = 'F'; *sp++ = ':';
        sp = hud_put_ms1(sp, g_last_frame_ticks);
        *sp++ = 'm'; *sp++ = 's';
        *sp++ = ' '; *sp++ = '('; *sp++ = 'B'; *sp++ = ':'; sp = hud_put_ms1(sp, g_snap_bg);
        *sp++ = ' '; *sp++ = 'W'; *sp++ = ':'; sp = hud_put_ms1(sp, g_snap_win);
        *sp++ = ' '; *sp++ = 'r'; *sp++ = ':'; sp = hud_put_ms1(sp, g_snap_rain);
        *sp++ = ' '; *sp++ = 'L'; *sp++ = ':'; sp = hud_put_ms1(sp, g_snap_lock);
        *sp++ = ' '; *sp++ = 'V'; *sp++ = ':'; sp = hud_put_ms1(sp, g_snap_vram);
        {   // X = time inside wm_compose_dirty() that none of the B/W/V stage timers cover
            uint64_t acc = g_snap_bg + g_snap_win + g_snap_vram;
            uint64_t other = g_last_frame_ticks > acc ? g_last_frame_ticks - acc : 0;
            *sp++ = ' '; *sp++ = 'X'; *sp++ = ':'; sp = hud_put_ms1(sp, other);
        }
        *sp++ = ')'; *sp++ = ' ';
        *sp = '\0';

        // ── Build HUD string ────────────────────────────────────────────────
        char p1_str[8], tc_str[8], ut_str[8];
        to_str(g_cpu_usage_pct, p1_str);
        to_str(g_task_count, tc_str);
        to_str(g_tick_count / 1000, ut_str);

        char* d = cpu_msg; const char* p;
        p = "CPU0: "; while(*p) *d++ = *p++;
        p = p1_str;   while(*p) *d++ = *p++;
        p = "%";      while(*p) *d++ = *p++;
        p = states_buf; while(*p) *d++ = *p++;
        p = " | T:";   while(*p) *d++ = *p++;
        p = tc_str;   while(*p) *d++ = *p++;
        p = " | Up:";  while(*p) *d++ = *p++;
        p = ut_str;   while(*p) *d++ = *p++;
        p = "s";      while(*p) *d++ = *p++;
        p = " | ";    while(*p) *d++ = *p++;
        if(g_gpu_flip_cadence.last_interval && d-cpu_msg < HUD_MSG_CAP-32){
            p = "Flip:"; while(*p) *d++ = *p++;
            d = hud_put_ms1(d,g_gpu_flip_cadence.last_interval);
            p = "ms | "; while(*p) *d++ = *p++;
        }
        auto add_gpu=[&](const char* s) {
            while(*s && d-g_desktop_hud.cpu_msg<HUD_MSG_CAP-2) *d++=*s++;
        };
        if (nvidia::monitor::owner) {
            GpuDisplay display{};
            const auto gpu=nvidia::monitor::gpu.read(g_tick_count,display);
            auto number=[&](unsigned v) {char buf[24];to_str(v,buf);add_gpu(buf);};
            add_gpu("RTX 5080 ");
            if (!gpu.accelerated) add_gpu("software");
            else {
                add_gpu(display.flips ? "flip " : "copy ");
                number((display.refresh_millihz+500)/1000);add_gpu("Hz ");
                number((display.fps_tenths+5)/10);add_gpu("fps");
                if (gpu.clock_valid) {add_gpu(" ~");number(gpu.actual_mhz);add_gpu("MHz");}
            }
        } else add_gpu(g_gpu_status);
        *d = '\0';

        cpu_color = g_cpu_usage_pct < 50 ? 0xFF88FF88 :
                    g_cpu_usage_pct < 80 ? 0xFFFFDD44 : 0xFFFF6644;
    }
    auto bounds=[](const char* msg,int top,int bottom){
        int width=strlen(msg)*8;
        int x=(int)fb->width-width-20;
        if(x<0)x=0;
        int left=x>6?x-6:0;
        return visibility_intersect({left,top,left+width+12,bottom},{0,0,(int)fb->width,(int)fb->height});
    };
    ram=bounds(ram_msg,14,34);
    cpu=bounds(cpu_msg,34,50);
}
static void wm_draw_desktop_hud(uint32_t min_y,uint32_t max_y){
    wm_sample_desktop_hud();
    auto line=[&](VisibleRect bounds,const char* msg,int y,uint32_t color){
        if(!visibility_valid(bounds)||bounds.y2<=(int)min_y||bounds.y1>(int)max_y)return;
        for(int row=bounds.y1;row<bounds.y2;++row){
            if(row<(int)min_y||row>(int)max_y)continue;
            auto* dst=(uint32_t*)(g_master_backbuffer+(uint64_t)row*fb->pitch);
            memset_32(dst+bounds.x1,0xCC1A1F35,bounds.x2-bounds.x1);
        }
        int x=(int)fb->width-(int)strlen(msg)*8-20;
        wm_draw_mono_string(x>0?x:0,y,msg,color);
    };
    line(g_desktop_hud.ram,g_desktop_hud.ram_msg,20,0xFFEEEEFF);
    line(g_desktop_hud.cpu,g_desktop_hud.cpu_msg,38,g_desktop_hud.cpu_color);
}

static bool wm_prepare_retained_animation(Window* animation){
#if GPU_RETAINED_MENU
    if(g_menu_open&&!wm_retained_menu_ready()&&!g_clipboard_open&&!g_taskbar_popup)
        wm_draw_start_menu(0,0,true);
#endif
    if(!animation||!animation->buffer||!wm_window_shown(animation)||
       !animation->chrome_drawn||animation->premultiplied||
       animation->canvas_width!=animation->w||animation->canvas_height!=animation->h||
       (g_menu_open&&!wm_retained_menu_ready())||!g_gpu_compose_hook)return false;
    bool above=false,found=false,maximized=false;
    VisibleRect covers[MAX_WINDOWS+3];unsigned count=0;
    GpuSceneClient client{};
    g_retained_animation_layer_count=0;g_retained_animation_alpha=false;
    g_retained_animation_opaque_pixels=0;
    {
    TtyIrqGuard guard;
    if(g_menu_open&&!wm_retained_menu_ready())return false;
    g_retained_menu_key=g_menu_open?wm_menu_pixel_key():0;
    g_retained_popup_layout=wm_retained_popup_layout();
    // Shell popups are opaque. Keep their pixels in both retained scanouts
    // and exclude them from Rainbow AND every overlying alpha layer. Hover,
    // scrolling and content damage still use the ordinary popup renderer.
    if(g_retained_popup_layout){
        auto panel=wm_shell_popup_panel();
        if(!panel.count)return false;
        covers[count++]={panel.x,panel.y,panel.x+panel.w,panel.y+panel.h};
    }
    if(g_menu_open){int x,y,w,h;wm_menu_geom(&x,&y,&w,&h);
        g_retained_menu_panel=visibility_intersect({x,y,x+w,y+h},{0,0,(int)fb->width,(int)fb->height});}
    for(int s=0;s<g_window_count;++s){
        auto* win=g_window_list[g_window_order[s]];
        if(!win||!wm_window_shown(win))continue;
        if(win->maximized)maximized=true;
        if(wm_glass_needs_backdrop(win))return false;
        if(win==animation){above=true;found=true;continue;}
        if(!above)continue;
        WinRect r;wm_get_win_rect(win,&r);
        if(!r.visible)continue;
        auto outer=VisibleRect{r.x1,r.y1,r.x2,r.y2};
        covers[count++]=win->premultiplied?VisibleRect{r.x1,r.y1,r.x2,r.y1+(int)g_title_h}:outer;
        auto& layer=g_retained_animation_layers[g_retained_animation_layer_count++];
        layer.id=win->id;
        layer.client={outer,{r.x1,r.y1+(int)g_title_h,r.x2,r.y2},win->buffer,
            (uint32_t)win->canvas_width,(uint32_t)win->canvas_height,win->buffer_pitch,
            true,false,!win->maximized,win->premultiplied,0};
        const auto& published=wm_frame_publication(win);
        if(published.pixels&&!g_gpu_quarantine_sources){
            layer.client.pixels=published.pixels;layer.client.width=published.width;
            layer.client.height=published.height;layer.client.pitch=published.width*4;
            layer.client.revision=published.revision;
            if(!published.video)layer.client.uploadBand=published.uploadBand;
        }
        layer.shadow=win->shadow_enabled&&!win->maximized;
        if(win->premultiplied){
            if(!g_gpu_render_hook)return false;
            g_retained_animation_alpha=true;
        }
    }
    if(!found)return false;
    if(!maximized&&animation->y<50){
        wm_sample_desktop_hud();
        covers[count++]=g_desktop_hud.ram;
        covers[count++]=g_desktop_hud.cpu;
    }
    WinRect r;wm_get_win_rect(animation,&r);
    client={{r.x1,r.y1,r.x2,r.y2},
        {r.x1,r.y1+(int)g_title_h,r.x2,r.y2},animation->buffer,
        (uint32_t)animation->w,(uint32_t)animation->h,(uint32_t)animation->w*4,
        true,true,!animation->maximized,false,0};
    g_retained_animation_layout=wm_retained_animation_layout();
    }
    g_retained_animation_plan.scroll=rain_scroll;
    g_retained_animation_plan.rainbow_colors=g_rainbow_wide;
    if(!gpu_retained_animation_plan(&g_retained_animation_plan,client,
        {0,0,(int)fb->width,(int)(fb->height-wm_effective_taskbar_h())},covers,count))return false;
#if GPU_OPAQUE_RETAIN
    // Published sources cannot be reused during this compositor frame. Scan
    // outside the IRQ guard; mutable/unpublished sources prove no coverage.
    static GpuOpaqueCoverage opaque_cache[MAX_WINDOWS];
    static VisibleRect opaque_covers[MAX_WINDOWS*GpuOpaqueCoverage::capacity];
    unsigned opaque_count=0;
#if GPU_ALPHA_REPAIR_BATCH
    g_top_alpha_opaque_count=0;
#endif
    for(unsigned s=0;s<g_retained_animation_layer_count;++s){
        const auto& c=g_retained_animation_layers[s].client;
        if(!c.premultiplied)continue;
        auto& coverage=opaque_cache[s];
        uint64_t started=GpuPerfTimer::now();
        if(coverage.update(c.pixels,c.width,c.height,c.pitch,c.revision)){
            ++g_gpu_perf.opaque_scans;g_gpu_perf.opaque_scan_ticks+=GpuPerfTimer::now()-started;
        }
        unsigned added=coverage.mapped(c.client,c.resize_grip?12:0,opaque_covers+opaque_count);
#if GPU_ALPHA_REPAIR_BATCH
        if(s+1==g_retained_animation_layer_count){
            g_top_alpha_opaque_count=added;
            for(unsigned i=0;i<added;++i)g_top_alpha_opaque[i]=opaque_covers[opaque_count+i];
        }
#endif
        opaque_count+=added;
    }
    if(opaque_count){
        uint64_t before=0,after=0;
        for(unsigned i=0;i<g_retained_animation_plan.count;++i){auto r=g_retained_animation_plan.copies[i].destination;
            before+=(uint64_t)(r.x2-r.x1)*(r.y2-r.y1);}
        if(!gpu_retained_opaque_cutouts(&g_retained_animation_plan,opaque_covers,opaque_count))return false;
        for(unsigned i=0;i<g_retained_animation_plan.count;++i){auto r=g_retained_animation_plan.copies[i].destination;
            after+=(uint64_t)(r.x2-r.x1)*(r.y2-r.y1);}
        g_retained_animation_opaque_pixels=before-after;
    }
    // Revalidation uses the same frame-pinned publication and cutouts as the
    // repairs. A newer publication is sampled next frame; geometry changes
    // still rebuild the plan against the current window stack.
    auto hash=[&](uint64_t part){g_retained_animation_layout=(g_retained_animation_layout^part)*1099511628211ULL;};
    hash(opaque_count);
    for(unsigned i=0;i<opaque_count;++i){const auto& r=opaque_covers[i];
        hash((uint32_t)r.x1);hash((uint32_t)r.y1);hash((uint32_t)r.x2);hash((uint32_t)r.y2);}
#endif
    static GpuScenePlan alpha_plan{};
    for(unsigned s=0;s<g_retained_animation_layer_count;++s){
        const auto& c=g_retained_animation_layers[s].client;
        if(c.premultiplied&&!gpu_retained_alpha_plan(&alpha_plan,c,g_retained_animation_plan))return false;
    }
    return true;
}
static void wm_retained_animation_grip(const GpuSceneClient& client,VisibleRect clip){
    if(!client.resize_grip)return;
    for(int bottom=1;bottom<12;++bottom){
        int y=client.client.y2-1-bottom;
        if(y<clip.y1||y>=clip.y2)continue;
        auto* row=(uint32_t*)(g_master_backbuffer+(uint64_t)y*fb->pitch);
        for(int right=1;right<12;++right){
            int x=client.client.x2-1-right;
            if(x>=clip.x1&&x<clip.x2&&(right+bottom==6||right+bottom==10||right+bottom==14))row[x]=0xff81728f;
        }
    }
}
#if GPU_ALPHA_REPAIR_BATCH
static GpuDeferredAlpha g_deferred_alpha{};
static int g_deferred_alpha_id=0;
static void wm_begin_alpha_repairs(bool retained){
    g_deferred_alpha.clear();g_deferred_alpha_id=0;
    if(!retained||!g_retained_animation_layer_count)return;
    const auto& top=g_retained_animation_layers[g_retained_animation_layer_count-1];
    g_deferred_alpha_id=top.id;g_deferred_alpha.begin(top.client,true);
}
static bool wm_alpha_repairs_ready(){
    if(!g_deferred_alpha.count)return !g_deferred_alpha.failed;
    if(!g_retained_animation_layer_count)return false;
    const auto& top=g_retained_animation_layers[g_retained_animation_layer_count-1];
    return top.id==g_deferred_alpha_id&&g_deferred_alpha.ready(top.client,g_retained_animation_plan);
}
static void wm_cancel_alpha_repairs(){
    if(g_deferred_alpha.count)++g_gpu_perf.alpha_repair_cancels;
    g_deferred_alpha.clear();
}
#endif
static void wm_copy_cached_menu(VisibleRect r){
    for(int row=r.y1;row<r.y2;++row){
        uint64_t offset=(uint64_t)row*fb->pitch+r.x1*4;
        memcpy_vram_sse_headless(g_master_backbuffer+offset,g_menu_pixel_cache.pixels+offset,(r.x2-r.x1)*4);
    }
}

// Retained tray repairs share the full taskbar's renderer, including exact
// gradients, borders and text. Only this opaque strip is touched; no cached
// scanout pixels or alpha backgrounds are read back.
static void wm_draw_taskbar_tray(VisibleRect clip,bool background=true){
    if(wm_fullscreen_active())return;
    int32_t tb_y=(int32_t)fb->height-(int32_t)g_taskbar_h;
    clip=visibility_intersect(clip,{wm_tray_damage_left(),tb_y,(int)fb->width,(int)fb->height});
    if(!visibility_valid(clip))return;
    ResourceRead resource_read;
    int32_t old_left=g_ui_clip_left,old_right=g_ui_clip_right;
    int32_t old_top=g_ui_clip_top,old_bottom=g_ui_clip_bottom;
    g_ui_clip_left=clip.x1;g_ui_clip_right=clip.x2;g_ui_clip_top=clip.y1;g_ui_clip_bottom=clip.y2;
    uint32_t min_y=clip.y1,max_y=clip.y2-1;
    int32_t tbr1=clip.y1,tbr2=clip.y2-1;
    const int32_t sb_y=tb_y+5,sb_h=(int32_t)g_taskbar_h-10;
    if(background){
        // ── Background gradient (deep navy, lighter at top) ──────────────────
        for (int32_t y = tbr1; y <= tbr2; y++) {
            if ((uint32_t)y >= fb->height) break;
            uint32_t* drow = (uint32_t*)(g_master_backbuffer + (uint64_t)y * fb->pitch);
            uint32_t row_off = (uint32_t)(y - tb_y);
            uint32_t clr;
            if(g_taskbar_style==TASKBAR_SOFT)clr=row_off?0xff1b202f:0xff414c63;
            else if (row_off == 0) clr = 0xFF5a6490;   // bright shelf highlight
            else if (row_off == 1) clr = 0xFF303555;   // sub-highlight
            else {
                uint32_t t = ((row_off - 2) * 255) / (g_taskbar_h > 4 ? g_taskbar_h - 3 : 1);
                uint8_t r  = (uint8_t)(0x1c + (t * 4) / 255);
                uint8_t gc = (uint8_t)(0x20 + (t * 3) / 255);
                uint8_t bc = (uint8_t)(0x38 + (t * 5) / 255);
                clr = 0xFF000000 | ((uint32_t)r << 16) | ((uint32_t)gc << 8) | bc;
            }
            memset_32(drow+clip.x1,clr,clip.x2-clip.x1);
        }

    }
    // System tray: shared by full taskbar rendering and exact retained repairs.
    const int32_t TRAY_W = wm_tray_w();
    int32_t tray_x = (int32_t)fb->width - TRAY_W - 6;
    int32_t tray_y = sb_y, tray_h = sb_h;

    if(g_taskbar_style==TASKBAR_SOFT)
        wm_bar_face({tray_x,tray_y,TRAY_W,tray_h},min_y,max_y,false);
    else wm_draw_button(min_y,max_y,tray_x, tray_y, TRAY_W, tray_h,
            0xFF252a42, 0xFF1a1f35,
            0xFF303560, false,clip.x1,clip.x2);

    // Clock: time on top, date below (like the Windows taskbar). Only reads the cached g_clock.
    {
        uint32_t clock_scale = wm_clock_scale();
        int32_t fps_width=wm_fps_width();
        int32_t clock_x=(int)fb->width-6-wm_clock_width(),clock_width=wm_clock_width();
        if(battery::value.detected){
            const auto& state=battery::value;
            auto size=battery_icon_size(g_taskbar_h);
            int x=wm_battery_tray_x()+(g_taskbar_h-size.w)/2+g_taskbar_h/15,y=battery_icon_top(tray_y,tray_h,size.w);
            auto symbol=battery_symbol(state.status_known,state.charging,state.ac_known,state.ac);
            uint32_t fill=state.percent>=0&&state.percent<=15?0xffffb870:0xffd9dfef;
            for(int py=0;py<size.h;++py){
                int yy=y+py;if(yy<min_y||yy>max_y||yy<g_ui_clip_top||yy>=g_ui_clip_bottom||yy<0||yy>=(int)fb->height)continue;
                for(int px=0;px<size.w;++px){
                    int xx=x+px;if(xx<g_ui_clip_left||xx>=g_ui_clip_right||xx<0||xx>=(int)fb->width)continue;
                    auto* pixel=(uint32_t*)(g_master_backbuffer+(uint64_t)yy*fb->pitch)+xx;
                    auto coverage=battery_icon_layers(state.percent,symbol,px,py,size.w);
                    for(int layer=0;layer<5;++layer){
                        unsigned alpha=coverage.layer[layer];
                        if(!alpha)continue;
                        uint32_t ink=layer==0?0xff46516e:layer==1?0xffd9dfef:layer==2?fill:layer==3?0xff1a1f35:0xff95f5b0;
                        uint32_t color=0xff000000;
                        for(unsigned shift=0;shift<24;shift+=8)color|=(((((*pixel>>shift)&255)*(16-alpha)+((ink>>shift)&255)*alpha+8)/16)<<shift);
                        *pixel=color;
                    }
                }
            }
        }
        int size=volume_tray_icon_size((int)g_taskbar_h);
        int icon_x=wm_volume_tray_x()+(g_taskbar_h-size)/2;
        wm_draw_volume_icon(icon_x,tray_y+(tray_h-size)/2,size,g_audio_mixer.value.percent,g_audio_mixer.value.muted,min_y,max_y);
        int net_size=size+(size+5)/10;
        if(wm_wifi_present)
            wm_draw_network_icon(wm_wifi_tray_x()+(g_taskbar_h-net_size)/2,tray_y+(tray_h-net_size)/2,net_size,false,min_y,max_y);
        if(wm_ethernet_connected)
            wm_draw_network_icon(wm_ethernet_tray_x()+(g_taskbar_h-net_size)/2,tray_y+(tray_h-net_size)/2,net_size,true,min_y,max_y);
        char fps[32]="",count[16];to_str(g_desktop_fps,count);
        resources::append(fps,sizeof(fps),count);resources::append(fps,sizeof(fps)," FPS");
        int32_t ch = wm_text_height(clock_scale);
        int32_t fps_x=tray_x+(fps_width-wm_text_width(fps,clock_scale))/2;
        wm_draw_string(fps_x,tray_y+(tray_h-ch)/2,fps,0xFFE6E8FF,clock_scale);
        char tbuf[16], dbuf[16];
        int tl, dl = 0;
        if (g_clock_valid) {
            tl = rtc_format_time(g_clock, tbuf, CLOCK_SHOW_SECONDS != 0);
            dl = rtc_format_date(g_clock, dbuf);
        } else {
            tbuf[0] = '-'; tbuf[1] = '-'; tbuf[2] = ':'; tbuf[3] = '-'; tbuf[4] = '-'; tbuf[5] = 0;
            tl = 5;
        }
        bool two_lines = dl > 0 && tray_h >= 2 * ch + 2;
        int32_t ty0 = two_lines ? tray_y + (tray_h - (2 * ch + 2)) / 2
                                : tray_y + (tray_h - ch) / 2;
        wm_draw_string((uint32_t)(clock_x + (clock_width - wm_text_width(tbuf, clock_scale)) / 2), (uint32_t)ty0,
                       tbuf, 0xFFE6E8FF, clock_scale);
        if (two_lines)
            wm_draw_string((uint32_t)(clock_x + (clock_width - wm_text_width(dbuf, clock_scale)) / 2), (uint32_t)(ty0 + ch + 2),
                           dbuf, 0xFF9FA6CC, clock_scale);
    }

    // Separator between task area and tray
    for (int32_t y = sb_y + 4; y < sb_y + sb_h - 4; y++) {
        if (y < (int32_t)min_y || y > (int32_t)max_y) continue;
        if (y < 0 || (uint32_t)y >= fb->height) continue;
        uint32_t* drow = (uint32_t*)(g_master_backbuffer + (uint64_t)y * fb->pitch);
        int32_t sep = tray_x - 6;
        if(sep>=clip.x1&&sep<clip.x2)drow[sep]=0xFF404870;
        if(sep+1>=clip.x1&&sep+1<clip.x2)drow[sep+1]=0xFF1a1f35;
    }
    g_ui_clip_left=old_left;g_ui_clip_right=old_right;
    g_ui_clip_top=old_top;g_ui_clip_bottom=old_bottom;
}

static bool wm_repair_retained_foreground(VisibleRect r){
#if GPU_EXACT_REPAIRS
    // Clock/FPS damage is independent of the animation and window stack.
    // Avoid rebuilding every task button before the critical BCS/RCS chain.
    bool tray_clear=!g_menu_open;
    if(g_menu_open&&wm_retained_menu_ready()){
        int x,y,w,h;wm_menu_geom(&x,&y,&w,&h);
        tray_clear=y+h<=(int)(fb->height-wm_effective_taskbar_h());
    }
    bool popup_above_tray=!g_taskbar_popup&&!g_clipboard_open;
    if(g_taskbar_popup||g_clipboard_open){auto panel=wm_shell_popup_panel();
        popup_above_tray=panel.y+panel.h<=(int)(fb->height-wm_effective_taskbar_h());}
    if(tray_clear&&popup_above_tray&&
       r.x1>=wm_tray_damage_left()&&r.x2<=(int)fb->width&&
       r.y1>=(int)(fb->height-wm_effective_taskbar_h())&&r.y2<=(int)fb->height&&visibility_valid(r)){
        GpuPerfTimer timer(g_gpu_perf.tray_repair_ticks);
        wm_draw_taskbar_tray(r);
        ++g_gpu_perf.tray_repair_rects;
        g_gpu_perf.tray_repair_pixels+=(uint64_t)(r.x2-r.x1)*(r.y2-r.y1);
        return true;
    }
#endif
    // The opaque popup is replayed in full after the retained animation and
    // alpha chain. Its own content damage needs no reconstruction underneath.
    // Accept only the exact popup geometry captured by this retained frame.
    if(g_retained_popup_layout&&g_retained_popup_layout==wm_retained_popup_layout()){
        auto panel=wm_shell_popup_panel();
        if(visibility_valid(r)&&r.x1>=panel.x&&r.y1>=panel.y&&
           r.x2<=panel.x+panel.w&&r.y2<=panel.y+panel.h)return true;
    }
    // Shell bands can contain other decorations with wider repaint rules.
    if(r.y1<60||r.y2>(int)(fb->height-wm_effective_taskbar_h()))return false;
#if GPU_RETAINED_MENU
    const auto panel=g_retained_menu_panel;
    if(g_retained_menu_key&&wm_retained_menu_ready()&&g_menu_pixel_cache.key==g_retained_menu_key&&
       panel.x1<=r.x1&&panel.x2>=r.x2&&panel.y1<=r.y1&&panel.y2>=r.y2){
        wm_copy_cached_menu(r);
        ++g_gpu_perf.menu_cache_repairs;
        return true;
    }
#endif
#if GPU_ALPHA_REPAIR_BATCH && GPU_OPAQUE_RETAIN
    // Closing the menu can expose a proven fully opaque patch of an alpha
    // window. The destination underneath contributes zero to its final color.
    if(!g_retained_menu_key&&!g_menu_open&&!g_taskbar_popup&&g_deferred_alpha.active&&
       g_deferred_alpha.append_opaque(r,g_top_alpha_opaque,g_top_alpha_opaque_count,g_retained_animation_plan)){
        ++g_gpu_perf.opaque_repair_rects;
        return true;
    }
#endif
    return false;
}
static bool wm_draw_retained_animation([[maybe_unused]] uint64_t repair_menu_key){
    g_retained_scene_invalidated=false;
    const auto& plan=g_retained_animation_plan;
    if(!g_gpu_compose_hook)return false;
    const auto& client=plan.clients[0];
    // The first layer's shadow sees exactly the just-rendered procedural
    // background. Supply WB pixels instead of reading them back from WC RAM.
    alignas(64) static uint32_t background_row[8192];
    bool row_available=fb->width<=8192;
    if(row_available){
        int64_t phase=((int64_t)plan.scroll-client.client.x1)%720;
        if(phase<0)phase+=720;
        for(unsigned x=0;x<fb->width;++x){
            background_row[x]=0xff000000u|plan.rainbow_colors[phase];
            if(++phase==720)phase=0;
        }
    }
    // Tall exposed strips cost a complete BCS submission before alpha can
    // start. All scanlines of Rainbow have identical colors. Stream the hot
    // row directly into the retained hidden buffer for these layouts.
    // An opaque shell popup is a cutout, not a reason to regenerate the
    // fullscreen animation on the compositor CPU. Keep its BCS palette path.
    bool stream=false;
    if(GPU_BACKDROP_STREAM && row_available && g_retained_animation_alpha){
        for(unsigned i=0;i<g_retained_animation_layer_count;++i){
            const auto& layer=g_retained_animation_layers[i].client;
            if(layer.premultiplied && layer.client.x2-layer.client.x1<(int)fb->width &&
               layer.client.y2-layer.client.y1>=(int)fb->height/2)stream=true;
        }
    }
    if(stream){
        for(unsigned i=0;i<plan.count;++i){
            auto r=plan.copies[i].destination;
            for(int y=r.y1;y<r.y2;++y)
                memcpy_vram_sse_headless(g_master_backbuffer+(uint64_t)y*fb->pitch+r.x1*4,
                    background_row+r.x1,(r.x2-r.x1)*4);
        }
        vram_fence();
    }else if(!(g_retained_animation_alpha&&g_gpu_backdrop_copy_hook&&g_gpu_backdrop_copy_hook(plan))&&
             !g_gpu_compose_hook(plan))return false;
    for(unsigned i=0;i<plan.count;++i){
        auto clip=plan.copies[i].destination;
        g_gpu_perf.retained_animation_pixels+=(uint64_t)(clip.x2-clip.x1)*(clip.y2-clip.y1);
        wm_retained_animation_grip(client,clip);
    }
    static GpuScenePlan alpha_plan{};
    bool clean_background=row_available,used_background_row=false;
    static WindowShadowLayer shadow_layers[MAX_WINDOWS];
    static unsigned shadow_repeats[MAX_WINDOWS];
    for(unsigned s=0;s<g_retained_animation_layer_count;++s){
        const auto& layer=g_retained_animation_layers[s];
        shadow_layers[s]={layer.client.outer,layer.client.visible,layer.shadow};
    }
    window_shadow_runs(shadow_layers,g_retained_animation_layer_count,shadow_repeats);
    for(unsigned s=0;s<g_retained_animation_layer_count;++s){
        const auto& layer=g_retained_animation_layers[s];
        const auto& c=layer.client;
        for(unsigned i=0;i<plan.count;++i){
            auto clip=plan.copies[i].destination;
            if(shadow_repeats[s]){
                auto plain=clip;
                if(clean_background){
                    // CPU grip ink differs from the palette in the last rows.
                    if(client.resize_grip&&plain.y2>client.client.y2-12)plain.y2=client.client.y2-12;
                    if(visibility_valid(plain)){
                        window_shadow_draw(
                            {g_master_backbuffer,(int)fb->width,(int)(fb->height-wm_effective_taskbar_h()),(int)fb->pitch,background_row},
                            c.outer,plain,nullptr,0,shadow_repeats[s]);
                        used_background_row=true;
                    }
                    if(clip.y1<plain.y2)clip.y1=plain.y2;
                }
                if(visibility_valid(clip))window_shadow_draw(
                    {g_master_backbuffer,(int)fb->width,(int)(fb->height-wm_effective_taskbar_h()),(int)fb->pitch},
                    c.outer,clip,nullptr,0,shadow_repeats[s]);
            }
        }
        if(layer.shadow||c.premultiplied)clean_background=false;
        if(c.premultiplied){
            if(!gpu_retained_alpha_plan(&alpha_plan,c,plan))return false;
#if GPU_ALPHA_REPAIR_BATCH
            if(layer.id==g_deferred_alpha_id&&!g_deferred_alpha.combine(&alpha_plan))return false;
#endif
            if(alpha_plan.count&&(!g_gpu_render_hook||!g_gpu_render_hook(alpha_plan)))return false;
            for(unsigned i=0;i<plan.count;++i){
                auto clip=visibility_intersect(plan.copies[i].destination,c.client);
                if(!visibility_valid(clip))continue;
                wm_retained_animation_grip(c,clip);
            }
        }
    }
#if GPU_RETAINED_MENU
    auto menu_stable=[&](){TtyIrqGuard guard;
        return g_retained_menu_key?(wm_retained_menu_ready()&&wm_menu_pixel_key()==g_retained_menu_key):!g_menu_open;};
    auto finish_with_closing_menu=[&](){
        const auto panel=g_retained_menu_panel;
        {
            TtyIrqGuard guard;
            if(!g_retained_menu_key||g_menu_open||g_clipboard_open||g_taskbar_popup||
               g_menu_pixel_cache.key!=g_retained_menu_key||!visibility_valid(panel))return false;
            // Keep the in-flight frame complete. Repair the exposed area on the
            // next frame, even if this frame already took the close damage.
            wm_dirty_add(panel.x1,panel.x2-1,panel.y1,panel.y2-1);
            g_needs_refresh=true;
        }
#if GPU_FRAME_DIAGNOSTICS
        GpuCpuPhaseTimer cost(gpu_phase_cost(GpuFrameTimeline::MenuReplay),wm_trace_cpu_cycles);
#endif
        GpuPerfTimer timer(g_gpu_perf.menu_ticks);
        wm_copy_cached_menu(panel);
        g_gpu_perf.retained_menu_pixels+=(uint64_t)(panel.x2-panel.x1)*(panel.y2-panel.y1);
        ++g_gpu_perf.retained_menu_close_deferrals;
        return true;
    };
    bool repaint_panel=repair_menu_key!=g_retained_menu_key;
    bool closing_menu_replayed=false;
    if(!menu_stable()){
        // A new opaque panel can cover the finished frame. Moving or closing
        // the old one exposes pixels that may need a complete scene repair.
        if(g_menu_open&&!g_clipboard_open&&!g_taskbar_popup){
            wm_draw_start_menu(0,0,true);
            TtyIrqGuard guard;
            int x,y,w,h;wm_menu_geom(&x,&y,&w,&h);
            auto panel=visibility_intersect({x,y,x+w,y+h},{0,0,(int)fb->width,(int)fb->height});
            const auto& old=g_retained_menu_panel;
            bool compatible=!g_retained_menu_key||(panel.x1==old.x1&&panel.y1==old.y1&&panel.x2==old.x2&&panel.y2==old.y2);
            if(compatible&&wm_retained_menu_ready()){
                g_retained_menu_key=g_menu_pixel_cache.key;
                g_retained_menu_panel=panel;
                repaint_panel=true;
            }
        }
        if(!menu_stable()){
            closing_menu_replayed=finish_with_closing_menu();
            if(!closing_menu_replayed){g_retained_scene_invalidated=true;return true;}
        }
    }
    if(g_retained_menu_key&&!closing_menu_replayed){
#if GPU_FRAME_DIAGNOSTICS
        GpuCpuPhaseTimer cost(gpu_phase_cost(GpuFrameTimeline::MenuReplay),wm_trace_cpu_cycles);
#endif
        GpuPerfTimer timer(g_gpu_perf.menu_ticks);
        if(repaint_panel){
            auto panel=g_retained_menu_panel;
            wm_copy_cached_menu(panel);
            g_gpu_perf.retained_menu_pixels+=(uint64_t)(panel.x2-panel.x1)*(panel.y2-panel.y1);
        }else g_gpu_perf.retained_menu_pixels+=gpu_retained_overlay_replay(plan,g_retained_menu_panel,wm_copy_cached_menu);
        ++g_gpu_perf.retained_menu_frames;++g_gpu_perf.menu_reuses;
    }
    if(!closing_menu_replayed&&!menu_stable()&&!finish_with_closing_menu()){
        g_retained_scene_invalidated=true;
        return true;
    }
#endif
    // A popup may open, move or close while a GPU wait yields. The old
    // cutout cannot be presented as the new scene; use the existing retry.
    if(g_retained_popup_layout!=wm_retained_popup_layout()){
        g_retained_scene_invalidated=true;
        return true;
    }
    if(g_retained_popup_layout){
        // Popup pixels are topmost even when an earlier scene repair or a
        // deferred alpha draw touched their retained cutout. Replay the whole
        // panel with its own clip, independent of the last repair rectangle.
        ResourceRead resource_read;
        auto panel=wm_shell_popup_panel();
        int left=g_ui_clip_left,right=g_ui_clip_right,top=g_ui_clip_top,bottom=g_ui_clip_bottom;
        g_ui_clip_left=panel.x;g_ui_clip_right=panel.x+panel.w;
        g_ui_clip_top=panel.y;g_ui_clip_bottom=panel.y+panel.h;
        wm_render_shell_popup(panel.y,panel.y+panel.h-1);
        vram_fence();
        g_ui_clip_left=left;g_ui_clip_right=right;g_ui_clip_top=top;g_ui_clip_bottom=bottom;
        if(g_retained_popup_layout!=wm_retained_popup_layout()){
            g_retained_scene_invalidated=true;
            return true;
        }
    }
    ++g_gpu_perf.retained_animation_frames;
#if GPU_ALPHA_REPAIR_BATCH
    if(g_deferred_alpha.count){++g_gpu_perf.alpha_repair_frames;g_gpu_perf.alpha_repair_rects+=g_deferred_alpha.count;}
    g_deferred_alpha.clear();
#endif
    g_gpu_perf.opaque_retained_pixels+=g_retained_animation_opaque_pixels;
    if(g_retained_animation_alpha)++g_gpu_perf.retained_alpha_frames;
    if(used_background_row)++g_gpu_perf.shadow_row_frames;
    g_gpu_present_pending=true;
    return true;
}
static uint64_t g_gpu_fullscreen_fast_count=0;
static uint64_t g_gpu_scaled_fast_count=0;
static uint64_t g_gpu_retained_fast_count=0;
static uint64_t g_gpu_ordered_scene_count=0;
// Keep translucency on SIMD at every supported size: the former size-triggered
// switch to UC RCS blending caused a visible latency cliff. Opaque scaling
// remains on RCS. Mutable only for explicit driver regression fixtures.
static uint64_t g_cpu_alpha_pixel_limit=GPU_RCS_ALPHA?0:UINT64_MAX;
static uint64_t wm_gpu_perf_layout_signature(){
    TtyIrqGuard guard;
    uint64_t current=1469598103934665603ULL;
    auto hash=[&](uint64_t value){current=(current^value)*1099511628211ULL;};
    hash(g_menu_open);hash(g_clipboard_open);hash(g_taskbar_popup);hash(g_focused_win_id);
    for(int s=0;s<g_window_count;++s){
        auto* win=g_window_list[g_window_order[s]];
        hash(win->id);hash(wm_window_shown(win));
        hash((uint32_t)win->x);hash((uint32_t)win->y);hash(win->w);hash(win->h);
        hash(win->backdrop_blur);hash(win->premultiplied);hash(win->maximized);
#if GPU_FRAME_DIAGNOSTICS
        hash((unsigned)win->last_size_action);
#endif
    }
    return current;
}
#if GPU_WORKLOAD || GPU_FRAME_DIAGNOSTICS
// At most once per stable-layout observation; never print while holding IRQs.
static void wm_gpu_geometry_sample(uint64_t signature){
    struct Entry {
        int id;char title[40];GpuOcclusionLayer layer;
        unsigned width,height;bool rainbow,maximized,glass;
        const char* size_action;
    };
    static Entry entries[MAX_WINDOWS]{};unsigned count=0,rainbow=MAX_WINDOWS;
    {
        TtyIrqGuard guard;
        if(wm_gpu_perf_layout_signature()!=signature)return;
        for(int s=0;s<g_window_count&&count<MAX_WINDOWS;++s){
            auto* win=g_window_list[g_window_order[s]];
            if(!win||!wm_window_shown(win))continue;
            WinRect r;wm_get_win_rect(win,&r);if(!r.visible)continue;
            auto& e=entries[count];e.id=win->id;
            unsigned n=0;for(;n<sizeof(e.title)-1&&win->title[n];++n)e.title[n]=win->title[n];e.title[n]=0;
            e.layer={{r.x1,r.y1,r.x2,r.y2},{r.x1,r.y1+(int)g_title_h,r.x2,r.y2},win->premultiplied};
            e.width=win->canvas_width;e.height=win->canvas_height;
            const auto& published=wm_frame_publication(win);
            if(published.pixels&&!g_gpu_quarantine_sources){e.width=published.width;e.height=published.height;}
            e.maximized=win->maximized;e.rainbow=win->is_system&&win->type==WIN_TYPE_RAIN;
            e.glass=win->backdrop_blur;e.size_action=nullptr;
#if GPU_FRAME_DIAGNOSTICS
            constexpr const char* actions[]={"initial","edge-drag","button","double-click","restore-drag"};
            e.size_action=actions[(unsigned)win->last_size_action];
#endif
            if(e.rainbow)rainbow=count;
            ++count;
        }
    }
    static GpuOcclusionLayer layers[MAX_WINDOWS]{};
    static GpuOcclusionMetric metrics[MAX_WINDOWS]{};
    unsigned above=rainbow<count?count-rainbow-1:0;
    for(unsigned i=0;i<above;++i)layers[i]=entries[rainbow+1+i].layer;
    bool valid=rainbow<count&&gpu_occlusion_metrics(entries[rainbow].layer.client,
        {0,0,(int)fb->width,(int)(fb->height-wm_effective_taskbar_h())},layers,above,metrics);
    for(unsigned i=0;i<count;++i){
        const auto& e=entries[i];char line[512];char* end=line;
        auto text=[&](const char* value){while(*value&&end<line+sizeof(line)-1)*end++=*value++;};
        auto number=[&](uint64_t value){char digits[24];to_str(value,digits);text(digits);};
        auto coordinate=[&](int value){if(value<0){text("-");number(-(int64_t)value);}else number(value);};
        auto rect=[&](const char* label,VisibleRect r){text(label);coordinate(r.x1);text(",");coordinate(r.y1);
            text(",");coordinate(r.x2);text(",");coordinate(r.y2);};
        text("GPU geometry: layout=");number(signature);text(" stack=");number(i);
        if(rainbow<count){text(" order=");coordinate((int)i-(int)rainbow);}
        text(" id=");number(e.id);text(" title=");text(e.title);
        rect(" outer=",e.layer.outer);rect(" client=",e.layer.client);
        text(" source=");number(e.width);text("x");number(e.height);
        text(" alpha=");number(e.layer.alpha);text(" maximized=");number(e.maximized);
        text(" glass=");number(e.glass);
#if GPU_FRAME_DIAGNOSTICS
        text(" lastSize=");text(e.size_action?e.size_action:"initial");
#endif
        text(" metricsValid=");number(valid);
        if(i>rainbow&&valid){const auto& m=metrics[i-rainbow-1];
            text(" coverPx=");number(m.cover_pixels);text(" newlyHiddenPx=");number(m.newly_hidden_pixels);
            text(" lowerAlphaClientPx=");number(m.lower_alpha_client_pixels);}
        *end=0;print(line);
    }
}
#endif
// Bounded, coarse samples after layout/alpha changes. Phase times include GPU
// sleeps; these are elapsed milliseconds, not CPU utilization measurements.
static void wm_gpu_perf_sample(uint64_t now) {
    if(!g_desktop_ready||!tsc_hz)return;
    static uint64_t signature=0,started=0,frames=0;
    static GpuPerfCounters previous{};
    static unsigned remaining=0,printed=0;
    if(printed>=(GPU_FRAME_DIAGNOSTICS?48u:32u))return;
    uint64_t current=wm_gpu_perf_layout_signature();
    if(current!=signature||!started){
        signature=current;started=now;frames=g_compositor_frame;previous=g_gpu_perf;remaining=2;
#if GPU_FRAME_DIAGNOSTICS
        for(auto& sample:g_glass_cadence)sample={};
#endif
        if(GPU_RCS_ALPHA){
            for(auto& rejection:g_scanout_rejections)rejection={};
        }
        g_rain_slowest={};g_gpu_timeline_slowest={};g_gpu_execution_slowest={};g_gpu_timeline_last_latch=0;
        if(GPU_RCS_ALPHA)g_gpu_flip_cadence.last_tick=0;
        g_gpu_flip_cadence.reset_sample();
        return;
    }
    if(!remaining||now-started<tsc_hz*2)return;
    auto stats=g_gpu_perf;
#if GPU_WORKLOAD || GPU_FRAME_DIAGNOSTICS
    if(remaining==2)wm_gpu_geometry_sample(signature);
#endif
    char line[512];char* end=line;
    auto text=[&](const char* value){while(*value&&end<line+sizeof(line)-1)*end++=*value++;};
    auto number=[&](uint64_t value){char digits[24];to_str(value,digits);text(digits);};
    auto ms=[&](uint64_t value){number(value*1000/tsc_hz);};
    if(!g_gpu_compose_hook&&!g_gpu_present_hook){
        text("Software compositor: windowMs=");ms(now-started);
        text(" fps=");number(g_desktop_fps);text(" alphaDraws=");number(stats.cpu_alpha_draws-previous.cpu_alpha_draws);
        text(" alphaMs=");ms(stats.cpu_alpha_ticks-previous.cpu_alpha_ticks);
        text(" blurMs=");ms(stats.glass_ticks-previous.glass_ticks);
        text(" presentMs=");ms(stats.present_ticks-previous.present_ticks);
        text(" sceneMs=");ms(stats.scene_ticks-previous.scene_ticks);
        *end=0;print(line);--remaining;++printed;started=now;frames=g_compositor_frame;previous=stats;return;
    }
    text("GPU perf: window=");ms(now-started);text("ms loops=");number(g_compositor_frame-frames);
    text(" bcs=");number(stats.bcs_batches-previous.bcs_batches);
    text(" rcs=");number(stats.rcs_draws-previous.rcs_draws);
    text(" uploadKiB=");number((stats.upload_bytes-previous.upload_bytes)/1024);
    text(" reused=");number(stats.upload_reuses-previous.upload_reuses);
    text(" elapsed-ms scene=");ms(stats.scene_ticks-previous.scene_ticks);
    text(" present=");ms(stats.present_ticks-previous.present_ticks);
    text(" bcs=");ms(stats.bcs_wait-previous.bcs_wait);
    text(" rcs=");ms(stats.rcs_wait-previous.rcs_wait);
    text(" source=");ms(stats.upload_ticks-previous.upload_ticks);
    text(" handoff=");ms(stats.handoff_ticks-previous.handoff_ticks);
    text(" cpuAlpha=");number(stats.cpu_alpha_draws-previous.cpu_alpha_draws);
    text(" alphaKiPx=");number((stats.cpu_alpha_pixels-previous.cpu_alpha_pixels)/1024);
    text(" alphaMs=");ms(stats.cpu_alpha_ticks-previous.cpu_alpha_ticks);
    text(" rcsAlphaKiPx=");number((stats.rcs_alpha_pixels-previous.rcs_alpha_pixels)/1024);
    text(" alphaSavedKiPx=");number((stats.rcs_alpha_skipped-previous.rcs_alpha_skipped)/1024);
    *end=0;print(line);
    // Companion records share the window duration; keep each line bounded.
    end=line;text("GPU present: window=");ms(now-started);text("ms calls=");
    number(stats.present_calls-previous.present_calls);
    text(" elapsed-ms copy=");ms(stats.scanout_copy_ticks-previous.scanout_copy_ticks);
    text(" overlay=");ms(stats.overlay_ticks-previous.overlay_ticks);
    text(" flip=");ms(stats.flip_ticks-previous.flip_ticks);
    const auto cadence=g_gpu_flip_cadence;
    text(" intervals=");number(cadence.intervals);
    text(" avgFlipMs=");ms(cadence.intervals?cadence.total_ticks/cadence.intervals:0);
    text(" maxFlipMs=");ms(cadence.max_ticks);
    text(" skippedRefresh=");number(cadence.intervening_refreshes);
    text(" over2Refresh=");number(cadence.over_two_refreshes);
    text(" cpuCopies=");number(stats.scanout_cpu_copies-previous.scanout_cpu_copies);
    *end=0;print(line);
    end=line;text("GPU sleep: window=");ms(now-started);text("ms");
    auto sleeps=[&](const char* label,const GpuPerfSleep& value,const GpuPerfSleep& old){
        text(label);number(value.calls-old.calls);text("/");ms(value.ticks-old.ticks);
        text("/");number(value.at_least_2ms-old.at_least_2ms);
        text("/");number(value.at_least_10ms-old.at_least_10ms);
    };
    sleeps(" bcs=",stats.bcs_sleep,previous.bcs_sleep);
    sleeps(" rcs=",stats.rcs_sleep,previous.rcs_sleep);
    sleeps(" flip=",stats.flip_sleep,previous.flip_sleep);
    *end=0;print(line);
    if(GPU_RCS_ALPHA){
        end=line;text("GPU frame: layout=");number(signature);
        text(" menu=");number(g_menu_open);
        text(" clipboard=");number(g_clipboard_open);
        text(" taskbarPopup=");number(g_taskbar_popup);
        text(" directFlips=");number(stats.direct_flips-previous.direct_flips);
#if GPU_CURSOR_SAVE
        text(" cursorRestores=");number(stats.cursor_restores-previous.cursor_restores);
#endif
        text(" repairRects=");number(stats.repair_rects-previous.repair_rects);
        text(" repairKiPx=");number((stats.repair_pixels-previous.repair_pixels)/1024);
        text(" seedKiB=");number((stats.scanout_seed_bytes-previous.scanout_seed_bytes)/1024);
        text(" menuMs=");ms(stats.menu_ticks-previous.menu_ticks);
        text(" menuRenders=");number(stats.menu_renders-previous.menu_renders);
        text(" menuReuses=");number(stats.menu_reuses-previous.menu_reuses);
          text(" animationFrames=");number(stats.retained_animation_frames-previous.retained_animation_frames);
          text(" animationKiPx=");number((stats.retained_animation_pixels-previous.retained_animation_pixels)/1024);
          text(" alphaFrames=");number(stats.retained_alpha_frames-previous.retained_alpha_frames);
          text(" shadowRowFrames=");number(stats.shadow_row_frames-previous.shadow_row_frames);
          text(" opaqueRetainedKiPx=");number((stats.opaque_retained_pixels-previous.opaque_retained_pixels)/1024);
          text(" opaqueScans=");number(stats.opaque_scans-previous.opaque_scans);
          text(" opaqueScanUs=");number((stats.opaque_scan_ticks-previous.opaque_scan_ticks)*1000000/tsc_hz);
        *end=0;print(line);
#if GPU_ALPHA_REPAIR_BATCH
          end=line;text("GPU alpha repair: layout=");number(signature);
          text(" frames=");number(stats.alpha_repair_frames-previous.alpha_repair_frames);
          text(" rects=");number(stats.alpha_repair_rects-previous.alpha_repair_rects);
          text(" cancels=");number(stats.alpha_repair_cancels-previous.alpha_repair_cancels);
          text(" localRects=");number(stats.alpha_local_rects-previous.alpha_local_rects);
          *end=0;print(line);
#endif
#if GPU_RETAINED_MENU || GPU_EXACT_REPAIRS
          end=line;text("GPU repair plan: layout=");number(signature);
          text(" cachedMenuRects=");number(stats.menu_cache_repairs-previous.menu_cache_repairs);
          text(" opaqueRepairRects=");number(stats.opaque_repair_rects-previous.opaque_repair_rects);
          text(" exactFrames=");number(stats.exact_repair_frames-previous.exact_repair_frames);
          text(" exactKiPx=");number((stats.exact_repair_pixels-previous.exact_repair_pixels)/1024);
          text(" menuFrames=");number(stats.retained_menu_frames-previous.retained_menu_frames);
          text(" menuKiPx=");number((stats.retained_menu_pixels-previous.retained_menu_pixels)/1024);
          text(" menuCloseDeferred=");number(stats.retained_menu_close_deferrals-previous.retained_menu_close_deferrals);
          text(" sceneBatches=");number(stats.scene_repair_batches-previous.scene_repair_batches);
          text(" sceneRects=");number(stats.scene_repair_rects-previous.scene_repair_rects);
          text(" cpuCopies=");number(stats.small_opaque_copies-previous.small_opaque_copies);
          text(" blurDraws=");number(stats.glass_draws-previous.glass_draws);
          text(" gpuBlurDraws=");number(stats.gpu_glass_draws-previous.gpu_glass_draws);
          text(" fusedDraws=");number(stats.fused_glass_draws-previous.fused_glass_draws);
          text(" masterCopyKiB=");number((stats.master_copy_bytes-previous.master_copy_bytes)/1024);
          text(" backdropStreamKiB=");number((stats.streamed_backdrop_bytes-previous.streamed_backdrop_bytes)/1024);
          text(" blurUs=");number((stats.glass_ticks-previous.glass_ticks)*1000000/tsc_hz);
          text(" trayRects=");number(stats.tray_repair_rects-previous.tray_repair_rects);
          text(" trayUs=");number((stats.tray_repair_ticks-previous.tray_repair_ticks)*1000000/tsc_hz);
          text(" rebases=");number(stats.transition_rebases);
          text(" rebaseFailed=");number(stats.transition_rebase_failed);
          *end=0;print(line);
#endif
          const auto& timeline=g_gpu_timeline_slowest;
#if GPU_FRAME_DIAGNOSTICS
          const char* pass_names[]={"half","quarter","final"};
          for(auto& frame:g_glass_cadence){
              if(!frame.arm)continue;
              const auto& g=frame.glass;
              auto us=[&](const char* label,uint64_t ticks){text(label);number(ticks*1000000/tsc_hz);};
              auto span=[&](const char* label,uint64_t first,uint64_t last){
                  if(first&&last>=first)us(label,last-first);else{text(label);text("-");}
              };
              end=line;text("Glass frame: layout=");number(signature);text(" frame=");number(g.frame);
              text(" refreshes=");number(frame.refreshes);text(" draws=");number(g.draws);text(" px=");number(g.pixels);
              text(" cached/staged/shader=");number(g.cached);text("/");number(g.staged);text("/");number(g.shader);
              span(" startGapUs=",frame.previous_latch,frame.begin);span(" beforeGlassUs=",frame.begin,g.first);
              span(" glassSpanUs=",g.first,g.last);span(" afterGlassUs=",g.last,g.present);
              span(" presentToArmUs=",g.present,frame.arm);span(" armToLatchUs=",frame.arm,frame.latch);
              *end=0;print(line);
              end=line;text("Glass finish: frame=");number(g.frame);
              span(" remainingLayersUs=",g.last,g.windows_done);span(" shellUs=",g.windows_done,g.shell_done);
              us(" taskbarUs=",g.taskbar_ticks);span(" beforeLockUs=",g.shell_done,g.lock_begin);
              span(" lockWaitUs=",g.lock_begin,g.lock_acquired);span(" overlaySetupUs=",g.lock_acquired,g.driver_entry);
              span(" planeCheckUs=",g.driver_entry,g.present);*end=0;print(line);
              end=line;text("Glass work: layout=");number(signature);text(" frame=");number(g.frame);
              us(" bcsBeforeGlassUs=",g.bcs_before);us(" rcsBeforeGlassUs=",g.rcs_before);
              us(" preArmBcsUs=",g.bcs_at_arm);us(" preArmRcsUs=",g.rcs_at_arm);us(" preArmCpuUs=",g.cpu_at_arm);
              us(" readUs=",g.stage_read);us(" filterUs=",g.stage_filter);us(" writeUs=",g.stage_write);
              us(" tintUploadUs=",g.upload);us(" halfUs=",g.pass_ticks[0]);us(" quarterUs=",g.pass_ticks[1]);
              us(" finalUs=",g.pass_ticks[2]);*end=0;print(line);
#if GPU_WORKLOAD
              const auto& work=frame.workload;
              end=line;text("Glass traffic: layout=");number(signature);text(" frame=");number(g.frame);
              const char* copies[]={" otherBytes="," rainbowBytes="," clientBytes="," scanoutBytes="};
              for(unsigned i=0;i<(unsigned)GpuCopyKind::Count;++i){text(copies[i]);number(work.copies[i].bytes);}
              text(" fillBytes=");number(work.fill_bytes);text(" blendPx=");number(work.blend_pixels);
              text(" opaquePx=");number(work.opaque_pixels);*end=0;print(line);
#endif
              frame={};
          }
          if(stats.staged_glass_draws!=previous.staged_glass_draws){
              end=line;text("CPU glass stage: layout=");number(signature);
              text(" draws=");number(stats.staged_glass_draws-previous.staged_glass_draws);
              text(" transferKiB=");number((stats.staged_glass_bytes-previous.staged_glass_bytes)/1024);
              *end=0;print(line);
          }
          for(int i=0;i<3;++i){
              const auto& now=stats.glass_pass[i];const auto& old=previous.glass_pass[i];
              uint64_t draws=now.draws-old.draws,samples=now.samples-old.samples;
              if(!draws)continue;
              end=line;text("GPU glass pass: layout=");number(signature);text(" pass=");text(pass_names[i]);
              text(" draws=");number(draws);text(" avgWallUs=");number((now.ticks-old.ticks)*1000000/tsc_hz/draws);
              text(" engineSamples=");number(samples);text(" avgEngineUs=");
              if(samples)number((now.engine_us-old.engine_us)/samples);else text("-");
              *end=0;print(line);
          }
#endif
          if(GPU_RCS_ALPHA){
              end=line;text("GPU alpha wait: layout=");number(signature);
              text(" windows=");number(stats.alpha_tail_windows-previous.alpha_tail_windows);
              text(" pollUs=");number((stats.alpha_tail_ticks-previous.alpha_tail_ticks)*1000000/tsc_hz);
              text(" predictionUs=");number(stats.alpha_tail_prediction_us);
              *end=0;print(line);
          }
          end=line;text("GPU timeline: layout=");number(signature);
          auto duration=[&](const char* label,uint64_t ticks){text(label);number(ticks*1000000/tsc_hz);};
          auto phase=[&](const char* label,uint64_t tick){
              text(label);
              if(tick&&timeline.begin&&tick>=timeline.begin)number((tick-timeline.begin)*1000000/tsc_hz);
              else text("-");
          };
          duration(" intervalUs=",timeline.interval());
          duration(" startGapUs=",timeline.previous_latch&&timeline.begin>=timeline.previous_latch?
                   timeline.begin-timeline.previous_latch:0);
          phase(" composeUs=",timeline.compose);phase(" submitUs=",timeline.first_submit);
          phase(" readyUs=",timeline.last_ready);phase(" armUs=",timeline.arm);
          phase(" latchUs=",timeline.latch);phase(" finishUs=",timeline.finish);
          duration(" cpuUs=",timeline.cpu);duration(" bcsUs=",timeline.bcs);
          duration(" rcsUs=",timeline.rcs);duration(" sleepUs=",timeline.sleep);
          text(" bcsBatches=");number(timeline.bcs_batches);
          text(" rcsDraws=");number(timeline.rcs_draws);
          text(" refreshes=");number(timeline.refreshes);
          text(" flipPolls=");number(timeline.flip_polls);
          duration(" maxFlipSleepUs=",timeline.max_flip_sleep);
          phase(" refreshSeenUs=",timeline.first_refresh);
          phase(" surfaceSeenUs=",timeline.first_live);
          *end=0;print(line);
          const auto& execution=g_gpu_execution_slowest;
#if GPU_FRAME_DIAGNOSTICS
          if(timeline.max_flip_sleep){
              end=line;text("GPU flip wake: layout=");number(signature);
              duration(" maxSleepUs=",timeline.max_flip_sleep);
              duration(" sleepToReadyUs=",timeline.sleep_to_ready);
              duration(" readyToResumeUs=",timeline.ready_to_resume);
              text(" readyLateTicks=");number(timeline.ready_late_ticks);
              text(" resumeLateTicks=");number(timeline.resume_late_ticks);
              text(" readyPid=");if(timeline.sleep_ready_pid<0)text("-");else number(timeline.sleep_ready_pid);
              *end=0;print(line);
          }
          auto frame_diagnostics=[&](const char* sample,const GpuFrameTimeline& trace){
              end=line;text("GPU planning: layout=");number(signature);text(" sample=");text(sample);
              text(" intervalUs=");number(trace.interval()*1000000/tsc_hz);
              const char* labels[]={" prepare="," direct="," merge="," pack="," regions="," repairs=",
                                    " revalidate="," menuBuild="," menuReplay="," fallback="};
              uint64_t invalid=0;
              for(unsigned i=0;i<GpuFrameTimeline::PhaseCount;++i){text(labels[i]);
                  number(trace.planning[i].wall*1000000/tsc_hz);text("/");
                  number(trace.planning[i].cpu*1000000/tsc_hz);invalid+=trace.planning[i].invalid;}
              text(" invalid=");number(invalid);*end=0;print(line);
              end=line;text("GPU phase: layout=");number(signature);text(" sample=");text(sample);
              text(" intervalUs=");number(trace.interval()*1000000/tsc_hz);
              uint64_t span=0;
              auto point=[&](const char* label,const GpuDisplayPhase& p){text(label);number(p.valid);text("/");
                  number(p.frame);text("/");number(p.line());text("/");number(p.live&0xfffff000u);
                  if(p.valid&&p.last-p.first>span)span=p.last-p.first;};
              point(" prev=",trace.display_previous);point(" start=",trace.display_start);
              point(" before=",trace.display_before);point(" after=",trace.display_after);
              point(" observed=",trace.display_latch);
              text(" armWindowUs=");number(trace.display_after.first>=trace.display_before.last?
                  (trace.display_after.first-trace.display_before.last)*1000000/tsc_hz:0);
              text(" maxReadUs=");number(span*1000000/tsc_hz);*end=0;print(line);
          };
          frame_diagnostics("worst",timeline);frame_diagnostics("gpu",execution);
          if(execution.gt_clock_sampled){
              end=line;text("GPU live GT: layout=");number(signature);
              text(" intervalUs=");number(execution.interval()*1000000/tsc_hz);
              text(" requestedMHz=");number(execution.gt_requested_mhz);
              text(" actualMHz=");number(execution.gt_actual_mhz);*end=0;print(line);
          }
#endif
          auto engine_timing=[&](const char* engine,const GpuExecutionTiming& timing,bool blitter){
              end=line;text("GPU execution: layout=");number(signature);
              text(" engine=");text(engine);text(" samples=");number(timing.samples);
              text(" invalid=");number(timing.invalid);
              text(" frameIntervalUs=");number(execution.interval()*1000000/tsc_hz);
              text(" observedUs=");number(timing.observed_us);
              text(" queueUs=");number(timing.queue_us);text(" setupUs=");number(timing.setup_us);
              text(blitter?" workUs=":" parseUs=");number(timing.parse_us);text(" rtUs=");number(timing.rt_us);
              text(" drainUs=");number(timing.drain_us);text(" tailUs=");number(timing.tail_us);
              *end=0;print(line);
          };
          engine_timing("BCS",execution.bcs_gpu,true);engine_timing("RCS",execution.rcs_gpu,false);
#if GPU_WORKLOAD
          // Work and hardware timings are from the same sampled frame.
          const auto& work=execution.workload;
          end=line;text("GPU workload: layout=");number(signature);
          text(" frameIntervalUs=");number(execution.interval()*1000000/tsc_hz);
          text(" bcsSamples=");number(execution.bcs_gpu.samples);
          text(" rcsSamples=");number(execution.rcs_gpu.samples);
          text(" bcsBatches=");number(execution.bcs_batches);
          const char* kinds[]={" other="," rainbow="," client="," scanout="};
          for(unsigned i=0;i<(unsigned)GpuCopyKind::Count;++i){
              text(kinds[i]);number(work.copies[i].ops);text("/");number(work.copies[i].bytes);
          }
          text(" fill=");number(work.fill_ops);text("/");number(work.fill_bytes);
          text(" fences=");number(work.fences);
          text(" rcsDraws=");number(work.rcs_draws);text(" rcsRects=");number(work.rcs_rects);
          text(" blendPx=");number(work.blend_pixels);text(" opaquePx=");number(work.opaque_pixels);
          *end=0;print(line);
#endif
        const auto& trace=g_rain_slowest;
        end=line;text("GPU Rainbow: policy=");text(g_cpu_alpha_pixel_limit?"SIMD":"RCS");
        text(" layout=");number(signature);
        text(" directFlips=");number(stats.direct_flips-previous.direct_flips);
        text(" intervalUs=");number(trace.interval*1000000/tsc_hz);
        text(" alphaDraws=");number(trace.alpha_draws);
        auto offset=[&](const char* label,uint64_t tick){
            text(label);
            if(tick)number((tick-trace.update)*1000000/tsc_hz);
            else text("-");
        };
        offset(" submitUs=",trace.alpha_submit);offset(" retiredUs=",trace.alpha_done);
        offset(" simdStartUs=",trace.simd_start);offset(" simdDoneUs=",trace.simd_done);
        offset(" copySubmitUs=",trace.copy_submit);offset(" copyDoneUs=",trace.copy_done);
        offset(" armUs=",trace.arm);offset(" latchUs=",trace.latch);
        *end=0;print(line);
        for(const auto& window:trace.windows){
            if(!window.passes)continue;
            end=line;text("GPU window: layout=");number(signature);
            text(" id=");number(window.id);text(" title=");text(window.title);
            text(" alpha=");number(window.alpha);text(" passes=");number(window.passes);
            auto us=[&](const char* label,uint64_t ticks){text(label);number(ticks*1000000/tsc_hz);};
            us(" startUs=",window.start-trace.update);us(" endUs=",window.end-trace.update);
            us(" shadowUs=",window.shadow);us(" chromeUs=",window.chrome);
            us(" gpuUs=",window.gpu);us(" clientUs=",window.client);
            us(" bcsUs=",window.bcs);us(" rcsUs=",window.rcs);
            *end=0;print(line);
        }
        auto signed_number=[&](int64_t value){
            if(value<0)text("-");
            number(value<0?0-(uint64_t)value:(uint64_t)value);
        };
        for(unsigned i=0;i<scanout_check_count;++i){
            auto& rejection=g_scanout_rejections[i];
            if(!rejection.count)continue;
            end=line;text("GPU direct: layout=");number(signature);
            text(" policy=");text(g_cpu_alpha_pixel_limit?"SIMD":"RCS");
            text(" blockedBy=");text(scanout_check_names[i]);
            text(" attempts=");number(rejection.count);
            text(" lastActual=");signed_number(rejection.actual);
            text(" expected=");signed_number(rejection.expected);
            *end=0;print(line);
            rejection={};
        }
        g_rain_slowest={};
        // Exclude the interval crossing a log write from the next sample.
        g_gpu_timeline_slowest={};
        g_gpu_execution_slowest={};
        g_gpu_timeline_last_latch=0;
        g_gpu_flip_cadence.last_tick=0;
    }
    --remaining;++printed;started=rdtsc_val();frames=g_compositor_frame;previous=stats;
    g_gpu_flip_cadence.reset_sample();
}
static void gpu_direct_end();
static bool gpu_direct_active();
static uint8_t* gpu_direct_cached_master();

static inline bool wm_compose_dirty_band(uint32_t min_x, uint32_t max_x,
                                     uint32_t min_y, uint32_t max_y, bool do_overlay = true,
                                     bool present = true,const VisibleRegion* repairs=nullptr) {
    bool skip_gpu_scene=false,first_attempt=true;
retry_scene:
    if(!first_attempt){
        gpu_direct_end();repairs=nullptr;
#if GPU_ALPHA_REPAIR_BATCH
        // The full CPU repaint below replaces even repairs deferred by earlier
        // calls. Replaying those clips later would blend their alpha twice.
        wm_cancel_alpha_repairs();
#endif
    }
    first_attempt=false;
    if (!fb || !fb->address || !g_master_backbuffer) return false;
    if (min_x>max_x || min_y>max_y || min_x>=fb->width || min_y>=fb->height) return false;
    if (max_x >= fb->width)  max_x = fb->width - 1;
    if (max_y >= fb->height) max_y = fb->height - 1;
    if (min_y > max_y || min_x > max_x) return false;
    VisibleRect menu_cover{};
    if(g_menu_open){
        int x,y,w,h;wm_menu_geom(&x,&y,&w,&h);
        menu_cover={x,y,x+w,y+h};
    }
    ++g_scene_compose_count;g_scene_compose_pixels+=(uint64_t)(max_x-min_x+1)*(max_y-min_y+1);
    ResourceRead resource_read;

    // Chrome/taskbar currently repaint whole horizontal spans on damaged rows.
    // Restore text across those same spans, clipping vertically to avoid blending
    // antialiasing twice onto rows whose backgrounds were not recomposed.
    g_ui_clip_left = 0; g_ui_clip_top = min_y;
    g_ui_clip_right = fb->width; g_ui_clip_bottom = max_y + 1;
    // Only the compositor calls this function. Keep frame snapshots off its
    // stack; nested visibility, GPU waits and timer interrupts need headroom.
    static WinRect rects[MAX_WINDOWS];static Window* frame_windows[MAX_WINDOWS];
    static int frame_order[MAX_WINDOWS];int frame_count;
    struct Source { uint32_t* pixels;int w,h;uint32_t pitch;bool alpha;uint64_t revision;bool glass;GpuUploadBand band{}; };
    static Source sources[MAX_WINDOWS]{};
    bool alpha_scene=false;
    {TtyIrqGuard guard;frame_count=g_window_count;
        for(int i=0;i<frame_count;++i){auto* win=g_window_list[i];frame_windows[i]=win;frame_order[i]=g_window_order[i];
            wm_get_win_rect(win,&rects[i]);sources[i]={win->buffer,win->canvas_width,win->canvas_height,win->buffer_pitch,win->premultiplied,0,win->backdrop_blur};
            if(rects[i].visible&&win->premultiplied)alpha_scene=true;
            if(rects[i].visible)gpu_launch_sample(win->id,g_compositor_frame);
            const auto& slot=wm_frame_publication(win);
            if(slot.pixels && !g_gpu_quarantine_sources)sources[i]={slot.pixels,slot.width,slot.height,(uint32_t)slot.width*4,win->premultiplied,slot.revision,win->backdrop_blur,slot.video?GpuUploadBand{}:slot.uploadBand};
            sources[i].glass=wm_glass_needs_backdrop(win);
            const auto& tint=nvidia::damage::rain.tint;
            if(nvidia::damage::active && ((tint.mode && tint.id==win->id) ||
               nvidia::damage::rain.stack.find(win->id)>=0))
                sources[i].glass=false; // the SM120 grid filters the moving backdrop
        }}
    const auto& nv_scene=nvidia::damage::rain;
    const bool stacked=nvidia::damage::active && nv_scene.stack.active;
    // For a desktop stack keep the actual wallpaper and opaque clients.
    // There is no Rainbow window to clear from the lower capture.
    int rain_z=stacked && nv_scene.stack.apps ? -1 : frame_count;
    if(stacked && !nv_scene.stack.apps)for(int s=0;s<frame_count;++s){
        auto* w=frame_windows[frame_order[s]];
        if(w && w->is_system && w->type==WIN_TYPE_RAIN){rain_z=s;break;}
    }
    int pane_z=frame_count;
    VisibleRect pane_bounds{};
    if(nvidia::damage::active && nv_scene.tint.mode){
        const auto& p=nv_scene.tint;
        pane_bounds={int(p.left),int(p.top),int(p.right),int(p.bottom)};
        for(int s=0;s<frame_count;++s)
            if(frame_windows[frame_order[s]]->id==p.id){pane_z=s;break;}
    }
    // Each blur samples its whole client. Expand intersecting damage to a
    // fixed point so stacked glass windows always sample freshly painted layers.
    // Keep the underlay complete even behind a popup. A visible blur
    // tap can sample a hidden neighbor across the edge of that popup.
    int occluders=stacked?(rain_z<0?0:rain_z):nv_scene.crossing()?pane_z:frame_count;
    bool expanded;
    do {
        expanded=false;
        for(int s=0;s<frame_count;++s){
            int i=frame_order[s];const auto& r=rects[i];
            if(!sources[i].glass || !r.visible)continue;
            auto area=visibility_intersect({r.x1,r.y1+(int)g_title_h,r.x2,r.y2},
                {0,0,(int)fb->width,(int)(fb->height-wm_effective_taskbar_h())});
            if(!visibility_valid(area)||area.y1>(int)max_y||area.y2<=(int)min_y)continue;
            bool bounded=min_y>=60 && max_y<fb->height-wm_effective_taskbar_h() &&
                (!g_menu_open||wm_retained_menu_ready());
            if(bounded && (area.x1>(int)max_x || area.x2<=(int)min_x))continue;
            if(s<occluders)occluders=s;
            if(area.y1<(int)min_y){min_y=area.y1;expanded=true;}
            if(area.y2>(int)max_y+1){max_y=area.y2-1;expanded=true;}
            if(area.x1<(int)min_x){min_x=area.x1;expanded=true;}
            if(area.x2>(int)max_x+1){max_x=area.x2-1;expanded=true;}
        }
    } while(expanded);
    if(occluders<frame_count){
        repairs=nullptr;menu_cover={};
        g_ui_clip_top=min_y;g_ui_clip_bottom=max_y+1;
    }
    static WindowShadowLayer shadow_layers[MAX_WINDOWS];
    static unsigned shadow_repeats[MAX_WINDOWS];
    static bool client_hidden[MAX_WINDOWS];
    static int background_clients[MAX_WINDOWS];unsigned background_count=0;
    for(int s=0;s<frame_count;++s){
        int i=frame_order[s];const auto& r=rects[i];
        client_hidden[i]=false;
        for(int t=s+1;r.visible&&t<occluders;++t){
            int higher=frame_order[t];const auto& cover=rects[higher];
            if(!cover.visible||sources[higher].alpha||!sources[higher].pixels)continue;
            if(cover.x1<=r.x1&&cover.y1<=r.y1&&cover.x2>=r.x2&&cover.y2>=r.y2){
                client_hidden[i]=true;break;
            }
        }
        shadow_layers[s]={{r.x1,r.y1,r.x2,r.y2},r.visible,
            frame_windows[i]->shadow_enabled&&!frame_windows[i]->maximized};
        if(s<occluders&&r.visible&&!client_hidden[i])background_clients[background_count++]=i;
    }
    window_shadow_runs(shadow_layers,frame_count,shadow_repeats);
    // Ignore shadow areas hidden by higher opaque windows. This preserves the
    // fullscreen fast paths and retained client updates away from shadow edges.
    auto exposed_shadow=[&](VisibleRect damage){
        for(int s=0;s<frame_count;++s){
            int i=frame_order[s];const auto& r=rects[i];
            if(!r.visible||!shadow_repeats[s])continue;
            VisibleRect outer{r.x1,r.y1,r.x2,r.y2};
            auto hit=visibility_intersect(window_shadow_bounds(outer),damage);
            if(!visibility_valid(hit))continue;
            VisibleRegion region{};region.count=1;region.rects[0]=hit;
            if(!visibility_subtract(&region,outer))return true;
            for(int t=s+1;t<occluders&&region.count;++t){
                int j=frame_order[t];if(!rects[j].visible)continue;
                auto cover=VisibleRect{rects[j].x1,rects[j].y1,rects[j].x2,rects[j].y2};
                if(sources[j].alpha)cover.y2=cover.y1+(int)g_title_h;
                if(cover.x1>=outer.x1&&cover.y1>=outer.y1&&cover.x2<=outer.x2&&cover.y2<=outer.y2)continue;
                if(!visibility_subtract(&region,cover))return true;
            }
            if(region.count)return true;
        }
        return false;
    };
    bool shadow_damage=exposed_shadow({(int)min_x,(int)min_y,(int)max_x+1,(int)max_y+1});
    bool show_desktop_stats=true;
    for(int i=0;i<frame_count;++i)
        if(rects[i].visible&&frame_windows[i]->maximized){show_desktop_stats=false;break;}

    // Only this thread owns the plan; keep its bounded storage off the kernel
    // stack. Match the existing full-width scene updates on damaged rows.
    static GpuScenePlan gpu_plan{};
    static GpuScenePlan render_plan{};
    static VisibleRegion retained_background{};
    render_plan.count=0;render_plan.accelerated=0;
    gpu_plan.client_count=frame_count;gpu_plan.scroll=rain_scroll;
    gpu_plan.rainbow_colors=g_rainbow_wide;
    gpu_plan.count=0;gpu_plan.accelerated=0;
    bool fullscreen_fast=false;
    bool scaled_fast=false;
    bool retained_fast=false;
    bool direct=gpu_direct_active();
    if(g_gpu_compose_hook && present && !skip_gpu_scene && !direct && !alpha_scene && !shadow_damage){
        for(int s=0;s<frame_count;++s){
            int index=frame_order[s];const auto& r=rects[index];auto* win=frame_windows[index];
            const auto& source=sources[index];
            gpu_plan.clients[s]={{r.x1,r.y1,r.x2,r.y2},{r.x1,r.y1+(int)g_title_h,r.x2,r.y2},
                source.pixels,(uint32_t)source.w,(uint32_t)source.h,source.pitch,
                win&&r.visible,win&&win->is_system&&win->type==WIN_TYPE_RAIN,win&&!win->maximized,source.alpha,source.revision,source.band};
        }
        if(!g_menu_open && !g_clipboard_open && !g_taskbar_popup)
            fullscreen_fast=gpu_rain_damage_plan(&gpu_plan,{(int)min_x,(int)min_y,(int)max_x+1,(int)max_y+1});
        if(!fullscreen_fast && g_gpu_render_hook){
            render_plan.client_count=frame_count;
            for(unsigned s=0;s<(unsigned)frame_count;++s)render_plan.clients[s]=gpu_plan.clients[s];
            if(!g_menu_open && !g_clipboard_open && !g_taskbar_popup)
                scaled_fast=gpu_scaled_damage_plan(&render_plan,
                    {(int)min_x,(int)min_y,(int)max_x+1,(int)max_y+1});
        }
        if(!fullscreen_fast && !scaled_fast && !g_menu_open && !g_clipboard_open && !g_taskbar_popup &&
           max_y<fb->height-wm_effective_taskbar_h() && (!show_desktop_stats||min_y>=60)){
            VisibleRect damage{(int)min_x,(int)min_y,(int)max_x+1,(int)max_y+1};
            gpu_scene_plan(&gpu_plan,damage,true);
            render_plan.client_count=frame_count;
            for(unsigned s=0;s<(unsigned)frame_count;++s)render_plan.clients[s]=gpu_plan.clients[s];
            if(g_gpu_render_hook)gpu_scaled_scene_plan(&render_plan,damage,true);
            retained_fast=gpu_retained_damage(gpu_plan,render_plan,damage,&retained_background);
        }
        if(!fullscreen_fast && !scaled_fast && !retained_fast)gpu_scene_plan(&gpu_plan,{0,(int)min_y,(int)fb->width,
            (int)(max_y+1 < fb->height-wm_effective_taskbar_h() ? max_y+1 : fb->height-wm_effective_taskbar_h())});
        if(!fullscreen_fast && !scaled_fast && !retained_fast && g_gpu_render_hook){
            gpu_scaled_scene_plan(&render_plan,{0,(int)min_y,(int)fb->width,
                (int)(max_y+1<fb->height-wm_effective_taskbar_h()?max_y+1:fb->height-wm_effective_taskbar_h())});
            gpu_plan.accelerated|=render_plan.accelerated;
        }
    }
    bool ordered_scene=direct||alpha_scene||(!fullscreen_fast&&!scaled_fast&&!retained_fast&&
        exposed_shadow({0,(int)min_y,(int)fb->width,(int)max_y+1}));
    // A cached Start painter clips even on a cache miss. Rebuilding its
    // private bitmap need not expand a hover/caret repair to entire rows.
    const bool cached_start=nvidia::damage::active && g_menu_pixel_cache.pixels &&
        g_menu_pixel_cache.capacity>=(uint64_t)fb->pitch*fb->height;
    bool bounded_scene=ordered_scene&&(!g_menu_open||cached_start||wm_retained_menu_ready())&&
        (min_y>=60||(GPU_EXACT_REPAIRS&&direct&&!show_desktop_stats))&&max_y<fb->height-wm_effective_taskbar_h();
    if(ordered_scene){
        // Shell/HUD paths still paint full rows. Ordinary client updates clip
        // background, cached chrome, shadows and clients to the real damage.
        if(!bounded_scene){min_x=0;max_x=fb->width-1;}
        g_ui_clip_left=min_x;g_ui_clip_right=max_x+1;
        gpu_plan.count=0;gpu_plan.accelerated=0;
        render_plan.count=0;render_plan.accelerated=0;
    }
    
    // Metrics reset (B/W/r/L are updated DURING the frame, V is from last)
    g_time_bg_ticks   = 0;
    g_time_win_ticks  = 0;
    g_time_rain_ticks = 0;
    g_time_lock_ticks = 0;
    g_time_vram_ticks = 0;

    uint64_t t0 = rdtsc_val();
    uint64_t t1, t2, t3;

    bool panel_only=false;
    if(nvidia::damage::active && (g_menu_open||g_taskbar_popup||g_clipboard_open) &&
       cached_start && !repairs && !direct && !g_gpu_present_hook && occluders==frame_count){
        auto p=menu_cover;
        if(!g_menu_open){
            const auto shell=wm_shell_popup_panel();
            if(shell.count)p={shell.x,shell.y,shell.x+shell.w,shell.y+shell.h};
        }
        panel_only=nv_scene.panel_only(g_clipboard_open?6u:unsigned(g_taskbar_popup),g_menu_open,
            {p.x1,p.y1,p.x2,p.y2,0},min_x,min_y,max_x+1,max_y+1);
    }
    if(panel_only){
        // The common blit below still restores the previous cursor, submits
        // damage and paints overlays. Dismissal repairs the old footprint.
        g_ui_clip_left=min_x;g_ui_clip_right=max_x+1;
        if(g_menu_open)wm_draw_start_menu(min_y,max_y);
        else wm_render_shell_popup(min_y,max_y);
        if(nv_scene.tint.mode){
            vram_fence();
            nv_scene.seal_opaque(g_master_backbuffer,fb->pitch,min_x,min_y,max_x+1,max_y+1);
        }
        nvidia::damage::work.panel=true;
        t1=t0;t2=rdtsc_val();g_time_win_ticks=t2-t1;
    }else if(retained_fast){
        // Only uncovered desktop gaps need CPU pixels. Window chrome and
        // unchanged clients remain in the master; GPU copies cover all other
        // damage, including the backgrounds beneath resize-grip decorations.
        for(unsigned i=0;i<retained_background.count;++i){
            auto r=retained_background.rects[i];
            for(int y=r.y1;y<r.y2;++y){
                auto* row=(uint32_t*)(g_master_backbuffer+(uint64_t)y*fb->pitch)+r.x1;
                if(g_wallpaper)memcpy_vram_sse_headless(row,
                    g_wallpaper+(uint64_t)y*fb->width+r.x1,(r.x2-r.x1)*4);
                else memset_32(row,0xFF008080,r.x2-r.x1);
            }
        }
        t1=rdtsc_val();g_time_bg_ticks=t1-t0;
        if(gpu_plan.count&&!g_gpu_compose_hook(gpu_plan)){
            skip_gpu_scene=true;g_rain_surface_current=false;
            min_x=0;min_y=0;max_x=fb->width-1;max_y=fb->height-1;goto retry_scene;
        }
        if(render_plan.count&&(!g_gpu_render_hook||!g_gpu_render_hook(render_plan))){
            g_gpu_render_hook=nullptr;
            min_x=0;min_y=0;max_x=fb->width-1;max_y=fb->height-1;goto retry_scene;
        }
        for(unsigned i=0;i<gpu_plan.client_count;++i){
            const auto& c=gpu_plan.clients[i];
            if(!c.visible||!c.resize_grip)continue;
            for(int bottom=1;bottom<12;++bottom)for(int right=1;right<12;++right){
                if(right+bottom!=6&&right+bottom!=10&&right+bottom!=14)continue;
                int x=c.client.x2-1-right,y=c.client.y2-1-bottom;
                if(x<(int)min_x||x>(int)max_x||y<(int)min_y||y>(int)max_y||
                   x<c.client.x1||y<c.client.y1||!gpu_scene_pixel_exposed(gpu_plan,i,x,y))continue;
                ((uint32_t*)(g_master_backbuffer+(uint64_t)y*fb->pitch))[x]=0xff81728f;
            }
        }
        ++g_gpu_retained_fast_count;
        t2=rdtsc_val();g_time_win_ticks=t2-t1;
    }else if(fullscreen_fast || scaled_fast){
        bool complete=scaled_fast?g_gpu_render_hook(render_plan):g_gpu_compose_hook(gpu_plan);
        if(!complete){
            if(scaled_fast)g_gpu_render_hook=nullptr;
            else {skip_gpu_scene=true;g_rain_surface_current=false;}
            min_x=0;min_y=0;max_x=fb->width-1;max_y=fb->height-1;goto retry_scene;
        }
        if(scaled_fast)++g_gpu_scaled_fast_count;else ++g_gpu_fullscreen_fast_count;
        t1=t0;t2=rdtsc_val();g_time_win_ticks=t2-t0;
    }else{

    if(ordered_scene)++g_gpu_ordered_scene_count;

    // Repairs share one snapshot and traverse the stack once. Keep exact clips
    // for CPU pixels too: drawing bounding-box holes would accumulate alpha.
    const VisibleRect scene_bounds{(int)min_x,(int)min_y,(int)max_x+1,(int)max_y+1};
    auto select_repair=[&](unsigned i){
        auto r=repairs?repairs->rects[i]:scene_bounds;
        min_x=r.x1;max_x=r.x2-1;min_y=r.y1;max_y=r.y2-1;
        g_ui_clip_left=bounded_scene?min_x:0;g_ui_clip_right=bounded_scene?max_x+1:fb->width;
        g_ui_clip_top=min_y;g_ui_clip_bottom=max_y+1;
    };
    unsigned repair_count=repairs?repairs->count:1;
    // Stage 1: Desktop wallpaper (hole-punched)
    for(unsigned repair=0;repair<repair_count;++repair){
    select_repair(repair);
    for (uint32_t y = min_y; y <= max_y; y++) {
        uint32_t* drow = (uint32_t*)(g_master_backbuffer + (uint64_t)y * fb->pitch);
        uint32_t* wrow = nullptr;
        if (g_wallpaper && y < fb->height) {
            wrow = g_wallpaper + (uint64_t)y * fb->width;
        }
        if (y >= fb->height - wm_effective_taskbar_h()) continue; // Taskbar area

        // Collect opaque spans for this scanline
        struct Span { int32_t x1, x2; };
        Span spans[MAX_WINDOWS+1];
        int num_spans = 0;
        
        for(unsigned at=0;at<background_count;++at){
            int i=background_clients[at];
            if ((int32_t)y >= rects[i].y1 && (int32_t)y < rects[i].y2 &&
                (!sources[i].alpha || (int32_t)y<rects[i].y1+(int32_t)g_title_h)) {
                // Intersects this scanline
                int32_t sx1 = rects[i].x1; if (sx1 < (int32_t)min_x) sx1 = min_x;
                int32_t sx2 = rects[i].x2; if (sx2 > (int32_t)max_x + 1) sx2 = max_x + 1;
                if (sx1 < sx2) {
                    spans[num_spans].x1 = sx1;
                    spans[num_spans].x2 = sx2;
                    num_spans++;
                }
            }
        }
        if((int)y>=menu_cover.y1 && (int)y<menu_cover.y2){
            int left=menu_cover.x1>(int)min_x?menu_cover.x1:min_x;
            int right=menu_cover.x2<(int)max_x+1?menu_cover.x2:max_x+1;
            if(left<right)spans[num_spans++]={left,right};
        }
        
        // Sort spans by x1
        for (int i = 1; i < num_spans; i++) {
            Span key = spans[i];
            int j = i - 1;
            while (j >= 0 && spans[j].x1 > key.x1) {
                spans[j + 1] = spans[j];
                j--;
            }
            spans[j + 1] = key;
        }

        // Draw the gaps between spans (desktop background)
        int32_t current_x = min_x;
        for (int i = 0; i < num_spans; i++) {
            if (current_x < spans[i].x1) {
                int32_t gap = spans[i].x1 - current_x;
                if (gap > 0) {
                    if (wrow) {
                        memcpy_vram_sse_headless(
                            (uint8_t*)(drow + current_x),
                            (uint8_t*)(wrow + current_x),
                            (uint32_t)gap * 4
                        );
                    } else {
                        memset_32(drow + current_x, 0xFF008080, gap);
                    }
                }
            }
            if (current_x < spans[i].x2) {
                current_x = spans[i].x2;
            }
        }
        
        // Draw any remaining background after the last span
        if (current_x <= (int32_t)max_x) {
            uint32_t gap = max_x - (uint32_t)current_x + 1;
            if (gap > 0) {
                if (wrow) {
                    memcpy_vram_sse_headless(
                        (uint8_t*)(drow + current_x),
                        (uint8_t*)(wrow + current_x),
                        gap * 4
                    );
                } else {
                    memset_32(drow + current_x, 0xFF008080, gap);
                }
            }
        }
    }
    
    }
    min_x=scene_bounds.x1;max_x=scene_bounds.x2-1;min_y=scene_bounds.y1;max_y=scene_bounds.y2-1;
    t1 = rdtsc_val();
    g_time_bg_ticks = t1 - t0;

    // Stage 2: Windows in stack order
    int first_window=0;
    {
        // An opaque client covering the entire repair hides every lower layer
        // on CPU fallback too. Caret updates must not repaint all idle windows.
        for(int s=0;s<frame_count;++s){
            int i=frame_order[s];const auto& r=rects[i];
            if(s<occluders && r.visible && sources[i].pixels &&
               !sources[i].alpha && r.x1<=(int)min_x && r.x2>(int)max_x &&
               r.y1+(int)g_title_h<=(int)min_y && r.y2>(int)max_y)first_window=s;
        }
    }
    for (int s = first_window; s < frame_count; s++) {
        int idx = frame_order[s];
        Window* win = frame_windows[idx];
        if (!win || !rects[idx].visible) continue;
        RainbowWindowTimer window_timer(idx,win->id,win->title,sources[idx].alpha);
        static GpuScenePlan layer_batch{};
        layer_batch.count=0;layer_batch.accelerated=0;
        unsigned layer_engine=0;
        for(unsigned repair=0;repair<repair_count;++repair){
        select_repair(repair);
        WinRect r = rects[idx];
        Source source_surface=sources[idx];int display_w=r.x2-r.x1,display_h=r.y2-r.y1-g_title_h;

        if(shadow_repeats[s]){
            VisibleRect covers[MAX_WINDOWS+1];unsigned cover_count=0;
            if(visibility_valid(menu_cover))covers[cover_count++]=menu_cover;
            for(int t=s+1;t<occluders;++t){
                int higher=frame_order[t];if(!rects[higher].visible)continue;
                const auto& cover=rects[higher];
                covers[cover_count++]={cover.x1,cover.y1,cover.x2,
                    sources[higher].alpha?cover.y1+(int)g_title_h:cover.y2};
            }
            window_shadow_draw({g_master_backbuffer,(int)fb->width,(int)(fb->height-wm_effective_taskbar_h()),(int)fb->pitch,
                                nullptr,stacked && s>rain_z ? VisibleRect{0,0,(int)fb->width,(int)fb->height} :
                                    s>pane_z?pane_bounds:VisibleRect{}},
                {r.x1,r.y1,r.x2,r.y2},{(int)min_x,(int)min_y,(int)max_x+1,(int)max_y+1},covers,cover_count,shadow_repeats[s]);
        }
        if(client_hidden[idx]){++g_scene_occluded_windows;continue;}

        int32_t dr1 = (r.y1 > (int32_t)min_y) ? r.y1 : (int32_t)min_y;
        // Window bounds and row loops are half-open; damage max_y is inclusive.
        // Omitting its last row leaves lower-window chrome in the saved scene,
        // later exposed by cursor restoration across a small caret repaint.
        int32_t bottom = (int32_t)max_y + 1;
        int32_t dr2 = (r.y2 < bottom) ? r.y2 : bottom;
        // Don't draw windows over taskbar area
        if (dr2 > (int32_t)(fb->height - wm_effective_taskbar_h())) dr2 = fb->height - wm_effective_taskbar_h();
        if (dr1 >= dr2) continue;

        // GPU plans already subtract higher opaque windows. Apply the same
        // coverage proof before CPU/client/chrome work: a fully covered body
        // contributes no pixels. Its exposed shadow was still composed above.
        VisibleRegion exposed{};
        auto body=visibility_intersect({r.x1,r.y1,r.x2,r.y2},
            {g_ui_clip_left,dr1,g_ui_clip_right,dr2});
        if(visibility_valid(body))exposed.rects[exposed.count++]=body;
        bool exact=true;
        if(visibility_valid(menu_cover))exact=visibility_subtract(&exposed,menu_cover);
        for(int t=s+1;exact&&exposed.count&&t<occluders;++t){
            int higher=frame_order[t];if(!rects[higher].visible)continue;
            const auto& cover=rects[higher];
            exact=visibility_subtract(&exposed,{cover.x1,cover.y1,cover.x2,
                sources[higher].alpha||!sources[higher].pixels?cover.y1+(int)g_title_h:cover.y2});
        }
        if(exact&&!exposed.count){++g_scene_occluded_windows;continue;}

        // Unified surface compositor: every window (system or user) is backed by its surface buffer
        window_timer.next(&RainbowWindowTrace::chrome);
        wm_draw_window_chrome(win,r.x1,r.y1,r.x2-r.x1,min_y,max_y,wm_window_icons(win).title);
        window_timer.next(&RainbowWindowTrace::gpu);
        bool glass_composited=false;
        if(source_surface.glass){
            auto area=visibility_intersect({r.x1,r.y1+(int)g_title_h,r.x2,r.y2},
                {(int)min_x,dr1,(int)max_x+1,dr2});
            if(visibility_valid(area)){
                GpuPerfTimer timer(g_gpu_perf.glass_ticks);
                ++g_gpu_perf.glass_draws;
#if GPU_FRAME_DIAGNOSTICS
                auto& details=g_gpu_timeline.glass;
                if(g_gpu_timeline.begin){
                    if(!details.draws){
                        details.first=GpuPerfTimer::now();
                        details.bcs_before=g_gpu_perf.bcs_wait-g_gpu_timeline.bcs;
                        details.rcs_before=g_gpu_perf.rcs_wait-g_gpu_timeline.rcs;
                    }
                    ++details.draws;details.pixels+=(uint64_t)(area.x2-area.x1)*(area.y2-area.y1);
                }
#endif
                vram_fence();
                if(direct){
                    GpuSceneClient tint{};
                    tint.width=source_surface.w;tint.height=source_surface.h;tint.pitch=source_surface.pitch;
                    tint.pixels=source_surface.pixels;tint.revision=source_surface.revision;
                    tint.client={r.x1,r.y1+(int)g_title_h,r.x2,r.y2};
                    auto hook=g_gpu_glass_hook?g_gpu_glass_hook:g_cpu_glass_scanout_hook;
                    if(!hook||!hook(area,tint.pixels?&tint:nullptr,glass_composited)){
                        g_gpu_glass_hook=nullptr;skip_gpu_scene=true;g_rain_surface_current=false;
                        min_x=min_y=0;max_x=fb->width-1;max_y=fb->height-1;goto retry_scene;
                    }
                    if(g_gpu_glass_hook)++g_gpu_perf.gpu_glass_draws;
#if GPU_FRAME_DIAGNOSTICS
                    if(g_gpu_glass_hook)++details.shader;else ++details.staged;
#endif
                }else{
                    g_cached_glass_frame=g_compositor_frame;
#if GPU_FRAME_DIAGNOSTICS
                    ++details.cached;
                    GpuPerfTimer filter_timer(details.stage_filter);
#endif
                    GlassOverlay tint{source_surface.pixels,source_surface.w,source_surface.h,(int)source_surface.pitch/4,
                                      display_w,display_h,area.x1-r.x1,area.y1-r.y1-(int)g_title_h};
                    glass_composited=tint.pixels&&source_surface.w>0&&source_surface.h>0;
                    window_glass_blur((uint32_t*)(g_master_backbuffer+(uint64_t)area.y1*fb->pitch)+area.x1,
                                      fb->pitch/4,area.x2-area.x1,area.y2-area.y1,glass_composited?&tint:nullptr);
                }
                vram_fence();
#if GPU_FRAME_DIAGNOSTICS
                details.last=GpuPerfTimer::now();
#endif
            }
        }
        if(glass_composited)++g_gpu_perf.fused_glass_draws;
        if (source_surface.pixels) {
            bool accelerated=(gpu_plan.accelerated & (uint32_t(1)<<s))!=0;
            bool ordered_accelerated=glass_composited;
            // The CPU row copier below can finish a small native opaque repair
            // directly in the hidden scanout, without submitting and waiting on BCS.
            auto copy_clip=visibility_intersect({r.x1,r.y1+(int)g_title_h,r.x2,r.y2},
                {(int)min_x,dr1,(int)max_x+1,dr2});
            bool small_copy=bounded_scene && direct && !skip_gpu_scene && g_gpu_compose_hook &&
                visibility_valid(copy_clip) && !source_surface.alpha &&
                !(win->is_system&&win->type==WIN_TYPE_RAIN) &&
                source_surface.w==display_w && source_surface.h==display_h &&
                (int64_t)(copy_clip.x2-copy_clip.x1)*(copy_clip.y2-copy_clip.y1)<=16384;
            if(!glass_composited && !small_copy && ordered_scene && present && !skip_gpu_scene &&
               !(source_surface.alpha&&alpha_cpu_eligible(
                   {r.x1,r.y1+(int)g_title_h,r.x2,r.y2},
                   {(int)min_x,dr1,(int)max_x+1,dr2},g_cpu_alpha_pixel_limit))){
                static GpuScenePlan ordered_plan{};
                GpuSceneClient client{{r.x1,r.y1,r.x2,r.y2},
                    {r.x1,r.y1+(int)g_title_h,r.x2,r.y2},source_surface.pixels,
                    (uint32_t)source_surface.w,(uint32_t)source_surface.h,source_surface.pitch,
                    true,win->is_system&&win->type==WIN_TYPE_RAIN,!win->maximized,source_surface.alpha,source_surface.revision,source_surface.band};
                ordered_plan.scroll=rain_scroll;ordered_plan.rainbow_colors=g_rainbow_wide;
                unsigned engine=gpu_ordered_scene_plan(&ordered_plan,client,{(int)min_x,(int)min_y,(int)max_x+1,dr2});
                VisibleRect opaque[MAX_WINDOWS+1];unsigned opaque_count=0;
                if(visibility_valid(menu_cover))opaque[opaque_count++]=menu_cover;
                for(int t=s+1;t<occluders;++t){
                    int higher=frame_order[t];if(!rects[higher].visible)continue;
                    const auto& cover=rects[higher];
                    opaque[opaque_count++]={cover.x1,cover.y1,cover.x2,
                        sources[higher].alpha?cover.y1+(int)g_title_h:cover.y2};
                }
                gpu_ordered_occlude(&ordered_plan,opaque,opaque_count);
                auto hook=engine==1?g_gpu_compose_hook:engine==2?g_gpu_render_hook:nullptr;
                if(hook){
                    bool deferred=false;
#if GPU_ALPHA_REPAIR_BATCH
                    if(engine==2&&bounded_scene&&!do_overlay&&gpu_direct_active()&&win->id==g_deferred_alpha_id){
                        bool topmost=true;
                        for(int t=s+1;t<occluders;++t)if(rects[frame_order[t]].visible){topmost=false;break;}
                        if(topmost)deferred=g_deferred_alpha.append(ordered_plan,g_retained_animation_plan);
                    }
#endif
                    if(repairs&&!deferred){
                        if((layer_engine&&layer_engine!=engine)||!gpu_scene_append_clips(&layer_batch,ordered_plan)){
                            skip_gpu_scene=true;g_rain_surface_current=false;
                            min_x=0;min_y=0;max_x=fb->width-1;max_y=fb->height-1;goto retry_scene;
                        }
                        layer_engine=engine;
                    }
                    bool streamed=!repairs&&!deferred&&engine==1&&alpha_scene&&g_gpu_backdrop_copy_hook&&
                        g_gpu_backdrop_copy_hook(ordered_plan);
                    if(!repairs&&!deferred&&!streamed&&ordered_plan.count&&!hook(ordered_plan)){
                        if(engine==2)g_gpu_render_hook=nullptr;
                        skip_gpu_scene=true;g_rain_surface_current=false;
                        min_x=0;min_y=0;max_x=fb->width-1;max_y=fb->height-1;goto retry_scene;
                    }
                    ordered_accelerated=true;
                }
            }
            window_timer.next(&RainbowWindowTrace::client);
            bool procedural_rain=win->is_system&&win->type==WIN_TYPE_RAIN&&!g_rain_surface_current;
            if(procedural_rain && (source_surface.w!=display_w||source_surface.h!=display_h)){
                rainbow_render_surface(source_surface.pixels,source_surface.w,source_surface.h,
                                       source_surface.pitch,rain_scroll,g_rainbow_wide);
                procedural_rain=false;g_rain_surface_current=true;
            }
            const auto& nv_tint=nvidia::damage::rain.tint;
            const int pane=stacked ? nv_scene.stack.find(win->id) : -1;
            const bool gpu_tint=nvidia::damage::active && (pane>=0 || (nv_tint.mode && nv_tint.id==win->id)) &&
                source_surface.alpha && source_surface.w>0 && source_surface.h>0;
            if(source_surface.alpha&&!glass_composited&&!gpu_tint){
                int alpha_top=dr1;
                if(ordered_accelerated&&alpha_top<r.y2-(win->maximized?0:12))
                    alpha_top=r.y2-(win->maximized?0:12);
                GpuPerfTimer timer(g_gpu_perf.cpu_alpha_ticks);
                uint64_t pixels=smp_alpha_render(
                    {(uint32_t*)g_master_backbuffer,(int)fb->width,(int)fb->height,(int)fb->pitch,
                     (stacked && s>rain_z) || (s>pane_z && nv_scene.has_alpha_overlay(win->id))},
                    {source_surface.pixels,source_surface.w,source_surface.h,(int)source_surface.pitch},
                    {r.x1,r.y1+(int)g_title_h,r.x2,r.y2},
                    {(int)min_x,alpha_top,(int)max_x+1,dr2});
                if(pixels){
                    ++g_gpu_perf.cpu_alpha_draws;g_gpu_perf.cpu_alpha_pixels+=pixels;
                    if(g_rain_trace.update){
                        if(!g_rain_trace.simd_start)g_rain_trace.simd_start=timer.started;
                        g_rain_trace.simd_done=rdtsc_val();
                    }
                }
            }
            static nvidia::damage::ScaledRow scaled_tint;
            bool tint_mapped=false;
            for (int32_t y = dr1; y < dr2; y++) {
                if (y < r.y1 + (int32_t)g_title_h) continue;
                if (accelerated && y < r.y2-(gpu_plan.clients[s].resize_grip?12:0)) continue;
                if (ordered_accelerated && y < r.y2-(win->maximized?0:12)) continue;
                uint32_t* drow = (uint32_t*)(g_master_backbuffer + (uint64_t)y * fb->pitch);
                int32_t ry = y - (r.y1 + (int32_t)g_title_h);
                int32_t wx = r.x1; if (wx < 0) wx = 0;
                int32_t ww = (r.x2 - r.x1); if (r.x1 < 0) ww += r.x1;
                if (wx + ww > (int32_t)fb->width) ww = (int32_t)fb->width - wx;
                if(bounded_scene){
                    int right=wx+ww;if(right>(int)max_x+1)right=max_x+1;
                    if(wx<(int)min_x)wx=min_x;
                    ww=right-wx;
                }
                if (ww > 0) {
                    uint32_t src_off = (uint32_t)(wx-r.x1);
                    if(stacked && s==rain_z){
                        // The base shader supplies the moving background.
                        __builtin_memset(drow+wx,0,ww*4);
                    }else if(gpu_tint){
                        if(pane>=0)nvidia::damage::layers.capture(nv_scene.stack,pane,drow,wx,wx+ww,y);
                        else nvidia::damage::under.capture(nvidia::damage::rain,drow,wx,wx+ww,y);
                        // Only on damage. Preserve premultiplied RGBA in the
                        // private desktop input. The shader emits opaque RGB.
                        const unsigned sy=(2ull*ry+1)*source_surface.h/(2ull*display_h);
                        const auto* row=(const uint32_t*)((const uint8_t*)source_surface.pixels+
                                                         uint64_t(sy)*source_surface.pitch);
                        if(source_surface.w==display_w) memcpy(drow+wx,row+src_off,ww*4);
                        else {
                            if(!tint_mapped)tint_mapped=scaled_tint.map(src_off,ww,source_surface.w,display_w);
                            if(tint_mapped)scaled_tint.copy(drow+wx,row);
                            else for(int px=0;px<ww;++px)
                                drow[wx+px]=row[(2ull*(src_off+px)+1)*source_surface.w/(2ull*display_w)];
                        }
                    }else if(source_surface.alpha){
                        // Optimized clipped blend above; retain the CPU grip.
                    }else if(procedural_rain&&g_rain_row_current)
                        memcpy(drow+wx,source_surface.pixels+src_off,ww*4);
                    else if(procedural_rain)
                        wm_fill_rainbow_row(drow+wx,ww,rain_scroll,src_off);
                    else if(source_surface.w==display_w&&source_surface.h==display_h)
                        memcpy_vram_sse_headless(drow + wx, (uint32_t*)((uint8_t*)source_surface.pixels + (uint64_t)ry * source_surface.pitch) + src_off, ww * 4);
                    else {
                        uint32_t sy=(uint64_t)ry*source_surface.h/display_h;
                        auto* source=(uint32_t*)((uint8_t*)source_surface.pixels+(uint64_t)sy*source_surface.pitch);
                        for(int32_t px=0;px<ww;++px)drow[wx+px]=source[(uint64_t)(src_off+px)*source_surface.w/display_w];
                    }
                    if(stacked && s>rain_z && !source_surface.alpha){
                        // Legacy opaque clients may write XRGB with X=0.
                        for(int px=wx;px<wx+ww;++px)drow[px]|=0xff000000u;
                    }
                    int from_bottom=r.y2-1-y;
                    if((accelerated?gpu_plan.clients[s].resize_grip:!win->maximized)&&from_bottom>=1&&from_bottom<12)for(int right=1;right<12;++right)
                        if(right+from_bottom==6||right+from_bottom==10||right+from_bottom==14){int px=r.x2-1-right;
                            if(px>=wx&&px<wx+ww)drow[px]=0xff81728f;}
                }
            }
            if(small_copy){vram_fence();++g_gpu_perf.small_opaque_copies;}
        }
        } // repair clips for this window
        if(repairs&&layer_batch.count){
            window_timer.next(&RainbowWindowTrace::gpu);
            auto hook=layer_engine==1?g_gpu_compose_hook:g_gpu_render_hook;
            if(!hook||!hook(layer_batch)){
                if(layer_engine==2)g_gpu_render_hook=nullptr;
                skip_gpu_scene=true;g_rain_surface_current=false;
                min_x=0;min_y=0;max_x=fb->width-1;max_y=fb->height-1;goto retry_scene;
            }
        }
    }
    min_x=scene_bounds.x1;max_x=scene_bounds.x2-1;min_y=scene_bounds.y1;max_y=scene_bounds.y2-1;
    g_ui_clip_left=bounded_scene?min_x:0;g_ui_clip_right=bounded_scene?max_x+1:fb->width;
    g_ui_clip_top=min_y;g_ui_clip_bottom=max_y+1;

    // Complete GPU writes before the CPU draws menus/HUD/cursor or reads the
    // master buffer. On a failed batch, recompute the whole scene through the
    // CPU path; the driver has disabled submission and quiesced or quarantined
    // its old destination so late DMA cannot corrupt the replacement buffer.
    if(gpu_plan.count && !g_gpu_compose_hook(gpu_plan)){
        skip_gpu_scene=true;
        g_rain_surface_current=false;
        min_x=0;min_y=0;max_x=fb->width-1;max_y=fb->height-1;
        // Reuse this frame instead of recursively consuming a second large
        // compositor stack frame. The backward jump releases ResourceRead.
        goto retry_scene;
    }

    // ── Shared shell control: taskbar and Start menu ─────────────────────────────
    if(render_plan.count && (!g_gpu_render_hook || !g_gpu_render_hook(render_plan))){
        g_gpu_render_hook=nullptr;
        min_x=0;min_y=0;max_x=fb->width-1;max_y=fb->height-1;
        goto retry_scene;
    }
    // Stage 2.5: Task Bar — Modern dark glass style
#if GPU_FRAME_DIAGNOSTICS
    g_gpu_timeline.glass.windows_done=rdtsc_val();
#endif
    int32_t tb_y = (int32_t)fb->height - (int32_t)g_taskbar_h;
    int32_t tbr1 = (tb_y > (int32_t)min_y) ? tb_y : (int32_t)min_y;
    int32_t tbr2 = (int32_t)max_y;
    if (!wm_fullscreen_active() && tbr1 <= tbr2) {
        // Blend icons and text in cached RAM before streaming these fully
        // rebuilt rows to the hidden display surface.
        auto* scanout=g_master_backbuffer;
        auto* cached=gpu_direct_cached_master();
        if(cached)g_master_backbuffer=cached;

        // ── Background gradient (deep navy, lighter at top) ──────────────────
        for (int32_t y = tbr1; y <= tbr2; y++) {
            if ((uint32_t)y >= fb->height) break;
            uint32_t* drow = (uint32_t*)(g_master_backbuffer + (uint64_t)y * fb->pitch);
            uint32_t row_off = (uint32_t)(y - tb_y);
            uint32_t clr;
            if(g_taskbar_style==TASKBAR_SOFT)clr=row_off?0xff1b202f:0xff414c63;
            else if (row_off == 0) clr = 0xFF5a6490;   // bright shelf highlight
            else if (row_off == 1) clr = 0xFF303555;   // sub-highlight
            else {
                uint32_t t = ((row_off - 2) * 255) / (g_taskbar_h > 4 ? g_taskbar_h - 3 : 1);
                uint8_t r  = (uint8_t)(0x1c + (t * 4) / 255);
                uint8_t gc = (uint8_t)(0x20 + (t * 3) / 255);
                uint8_t bc = (uint8_t)(0x38 + (t * 5) / 255);
                clr = 0xFF000000 | ((uint32_t)r << 16) | ((uint32_t)gc << 8) | bc;
            }
            memset_32(drow, clr, fb->width);
        }

        // ── Start button ─────────────────────────────────────────────────────
        auto start_button=wm_start_button_rect();
        int32_t sb_y=start_button.y1, sb_h=start_button.y2-start_button.y1;
        wm_draw_start_button(min_y,max_y);
        uint32_t char_h = wm_text_height(g_font_scale_100);
        
        wm_draw_taskbar_tray({0,tbr1,(int)fb->width,tbr2+1},false);

        // ── Window task buttons ───────────────────────────────────────────────
        const int32_t WBTN_GAP = (int32_t)(4 * fb->height) / 1080;
        auto desk=wm_desktop_button();
        bool viewing=g_taskbar_popup==8;
        bool hover=desk.contains(g_mouse_x,g_mouse_y);
        auto paint=[&](int x,int y,int w,int h,uint32_t ink){
            for(int row=y;row<y+h;++row){
                if(row<(int)min_y||row>(int)max_y||row<g_ui_clip_top||row>=g_ui_clip_bottom)continue;
                int left=flyout_max(x,g_ui_clip_left),right=flyout_min(x+w,g_ui_clip_right);
                if(right>left)memset_32((uint32_t*)(g_master_backbuffer+(uint64_t)row*fb->pitch)+left,ink,right-left);
            }
        };
        wm_bar_face(desk,min_y,max_y,viewing,hover);
        uint32_t fill=viewing?0xff394564:hover?0xff303b55:0xff272f43;
        int size=desk.h/2,offset=flyout_max(2,size/4);
        char number[16];to_str(g_desktop_workspace+1,number);
        int gap=flyout_max(2,desk.h/7),nw=wm_text_width(number,wm_clock_scale());
        int x=desk.x+(desk.w-size-offset-gap-nw)/2,y=desk.y+(desk.h-size)/2;
        wm_shell_control({x+offset,y,size,size-offset},2,0xffa69ce5,fill,min_y,max_y,paint);
        wm_shell_control({x,y+offset,size,size-offset},2,0xffedeaff,0xff675da1,min_y,max_y,paint);
        wm_draw_string(x+size+offset+gap,desk.y+(desk.h-(int)wm_text_height(wm_clock_scale()))/2,
                       number,0xffeeeaff,wm_clock_scale(),nw);
        auto tasks=wm_taskbar_snapshot();
        int32_t cur_x=tasks.layout.start;
        int32_t button_width=tasks.layout.width;

        for (int group = 0; group < tasks.layout.shown; group++) {
            Window* win = tasks.windows[tasks.layout.groups[group].representative];
            bool active = tasks.layout.groups[group].active;

            wm_bar_face({cur_x,sb_y,button_width,sb_h},min_y,max_y,active);

            if(win->minimized){
                int py=sb_y+sb_h-4;
                if(py>=(int)min_y&&py<=(int)max_y&&py>=0&&py<(int)fb->height){
                    auto* pixels=(uint32_t*)(g_master_backbuffer+(uint64_t)py*fb->pitch);
                    for(int px=cur_x+3;px<cur_x+button_width-3;++px)
                        if(px>=0&&px<(int)fb->width)pixels[px]=0xFF9C87BB;
                }
            }

            if (active&&g_taskbar_style==TASKBAR_CLASSIC) {
                int32_t bar_y = sb_y;
                if (bar_y >= (int32_t)min_y && bar_y <= (int32_t)max_y &&
                    bar_y >= 0 && (uint32_t)bar_y < fb->height) {
                    uint32_t* drow = (uint32_t*)(g_master_backbuffer + (uint64_t)bar_y * fb->pitch);
                    int32_t bar_x1 = cur_x + 2, bar_x2 = cur_x + button_width - 3;
                    if (bar_x1 < 0) bar_x1 = 0;
                    if (bar_x2 >= (int32_t)fb->width) bar_x2 = (int32_t)fb->width - 1;
                    if (bar_x2 > bar_x1) memset_32(drow + bar_x1, 0xFF6688FF, (uint32_t)(bar_x2 - bar_x1));
                }
            }

            const Image& task_icon=wm_window_icons(win).task;
            int32_t text_offset=8;
            if (task_icon.pixels) {
                wm_draw_icon(task_icon,cur_x+6,sb_y+((int32_t)sb_h-(int32_t)task_icon.height)/2,
                             cur_x,min_y,cur_x+button_width,max_y+1);
                text_offset=12+task_icon.width;
            }
            int32_t title_right=wm_draw_instance_badge(tasks.layout.groups[group].count,active,
                cur_x,sb_y,button_width,sb_h,cur_x+text_offset,min_y,max_y);
            if(title_right>cur_x+text_offset)wm_draw_string(cur_x + text_offset, sb_y + (int32_t)(sb_h - char_h) / 2,
                        win->title,
                        active ? 0xFFEEEEFF : g_taskbar_style==TASKBAR_SOFT?0xffc1c9de:0xFF8888AA,
                        g_font_scale_100, title_right-cur_x-text_offset);

            cur_x += button_width + WBTN_GAP;
        }
        if(tasks.layout.overflow_width){
            int x=tasks.layout.overflow_x,w=tasks.layout.overflow_width;
            wm_bar_face({x,sb_y,w,sb_h},min_y,max_y,g_taskbar_popup==1);
            int dot=sb_h>=40?3:2;
            int spacing=dot*2;
            int center_x=x+w/2,center_y=sb_y+sb_h/2;
            for(int i=-1;i<=1;++i)for(int y=center_y-dot/2;y<center_y-dot/2+dot;++y){
                if(y<(int)min_y||y>(int)max_y)continue;
                auto* pixels=(uint32_t*)(g_master_backbuffer+(uint64_t)y*fb->pitch);
                for(int dx=0;dx<dot;++dx){
                    int px=center_x+i*spacing-dot/2+dx;
                    if(px>=x&&px<x+w&&px>=0&&px<(int)fb->width)pixels[px]=0xffeeeeff;
                }
            }
        }
        if(g_bar_focus>=0){
            auto r=wm_bar_target(tasks.layout,g_bar_focus);
            uint32_t ink=0xffe0cbff;
            paint(r.x,r.y,r.w,2,ink);paint(r.x,r.y+r.h-2,r.w,2,ink);
            paint(r.x,r.y,2,r.h,ink);paint(r.x+r.w-2,r.y,2,r.h,ink);
        }
        if(cached){
            g_master_backbuffer=scanout;
            for(int y=tbr1;y<=tbr2;++y){
                uint64_t offset=(uint64_t)y*fb->pitch;
                memcpy_vram_sse_headless(scanout+offset,cached+offset,fb->width*4);
            }
            vram_fence();
        }
#if GPU_FRAME_DIAGNOSTICS
        g_gpu_timeline.glass.taskbar_ticks+=rdtsc_val()-g_gpu_timeline.glass.windows_done;
#endif
    }

    if(show_desktop_stats)wm_draw_desktop_hud(min_y,max_y);

    wm_taskbar_render_popup(min_y,max_y);
    wm_draw_start_menu(min_y,max_y);
    wm_clipboard_render_popup(min_y,max_y);
    if(pane_z<frame_count && nv_scene.count>1){
        vram_fence();
        nv_scene.seal_opaque(g_master_backbuffer,fb->pitch,g_ui_clip_left,min_y,g_ui_clip_right,max_y+1);
    }
    t2 = rdtsc_val();
#if GPU_FRAME_DIAGNOSTICS
    g_gpu_timeline.glass.shell_done=t2;
#endif
    g_time_win_ticks = t2 - t1;
    }

    if(!gpu_direct_active() && g_gpu_present_hook)
        g_master_scanout_damage.changed(bounded_scene?min_x:0,bounded_scene?max_x:fb->width-1,min_y,max_y);
    // Boot keeps the splash in VRAM until every part of the desktop is ready.
    // No cursor, overlay, GPU hook, or framebuffer write may precede this gate.
    if (!present) return false;

    // Present one complete scene after the final damage rectangle, including
    // cursor/ghost-only updates. Never copy partial scenes into live scanout.
    if(g_gpu_present_hook && g_desktop_ready){
        g_gpu_present_pending=true;
        if(!do_overlay)return false;
        uint64_t started=rdtsc_val();
#if GPU_FRAME_DIAGNOSTICS
        g_gpu_timeline.glass.lock_begin=started;
#endif
        while(__sync_lock_test_and_set(&g_vram_lock,1))__asm__ volatile("pause");
#if GPU_FRAME_DIAGNOSTICS
        g_gpu_timeline.glass.lock_acquired=rdtsc_val();
#endif
        OverlayFrame frame;wm_capture_overlay(&frame,{g_mouse_x,g_mouse_y,wm_cursor_edges(g_mouse_x,g_mouse_y),g_mouse_buttons});
        wm_overlay_present_unlocked(frame,true);
        bool success=g_gpu_present_hook!=nullptr;
        __sync_lock_release(&g_vram_lock);
        if(!success){min_x=0;min_y=0;max_x=fb->width-1;max_y=fb->height-1;goto retry_scene;}
        g_time_vram_ticks=rdtsc_val()-started;
        return true;
    }

    // Stage 3: Blit dirty rectangle to VRAM
    if (min_x > max_x || min_y > max_y) {
        vram_fence();
        return false;
    }
    uint32_t ptch = fb->pitch;
    uint32_t bw   = (max_x - min_x + 1) * 4;

    uint64_t lt0 = rdtsc_val();
    while (__sync_lock_test_and_set(&g_vram_lock, 1)) { __asm__ volatile("pause"); }
    g_time_lock_ticks = rdtsc_val() - lt0;

    // ── Compose cursor into master_backbuffer before blit ──────────────────
    // This ensures the cursor is ALWAYS included in the blit and there is
    // never a frame where the cursor is missing from VRAM.
    // We save the affected pixels first so we can restore backbuffer after.
    int32_t ccx = g_mouse_x, ccy = g_mouse_y;
    uint8_t cmb = g_mouse_buttons;
    static uint32_t cursor_save_buf[CURSOR_SPRITE_SIZE * CURSOR_SPRITE_SIZE];
    unsigned cursor_edges=wm_cursor_edges(ccx,ccy);
    OverlayFrame overlays;wm_capture_overlay(&overlays,{ccx,ccy,cursor_edges,cmb});
    // The CPU scene blit must use the same visibility snapshot as overlay
    // transitions, including fullscreen auto-hide and relative capture.
    ccx=overlays.cursor.x;ccy=overlays.cursor.y;
    for(int y=0;y<CURSOR_SPRITE_SIZE;++y){
        int sy=ccy+y-CURSOR_SPRITE_ORIGIN;if(sy<0||sy>=(int)fb->height)continue;
        auto* pixels=(uint32_t*)(g_master_backbuffer+(uint64_t)sy*ptch);
        for(int x=0;x<CURSOR_SPRITE_SIZE;++x){
            int sx=ccx+x-CURSOR_SPRITE_ORIGIN;if(sx<0||sx>=(int)fb->width)continue;
            cursor_save_buf[y*CURSOR_SPRITE_SIZE+x]=pixels[sx];
            uint32_t color=wm_cursor_color(cursor_edges,x-CURSOR_SPRITE_ORIGIN,y-CURSOR_SPRITE_ORIGIN,cmb);
            if(color)pixels[sx]=color;
        }
    }

    // ── Blit dirty rect (64-byte aligned for max throughput) ───────────────
    uint32_t min_x_aligned = min_x & ~15u; // 16-byte align for SSE (64 would be safer but might over-copy too much)
    uint32_t max_x_aligned = (max_x + 1 + 15) & ~15u;
    if (max_x_aligned > fb->width) max_x_aligned = fb->width;
    uint32_t bw_aligned = (max_x_aligned - min_x_aligned) * 4;

    // GPU path: one blitter copy of the whole dirty rect (synchronous: returns after the
    // fence, so the cursor restore below cannot race the blit). Falls back to the CPU
    // loop if the hook is unset or the GPU reported a problem. Active outlines
    // use the CPU span compositor so each blit includes their final pixels.
    bool gpu_done = false;
    if (g_gpu_flip_hook && !overlays.count&&!overlays.badge.count&&!overlays.selection.active()) gpu_done = g_gpu_flip_hook(min_x_aligned, min_y, max_x_aligned, max_y + 1);
    if (!gpu_done) {
        for (uint32_t y = min_y; y <= max_y; y++) {
            nvidia::damage::mark(min_x_aligned,max_x_aligned,y);
            uint8_t* dst = (uint8_t*)fb->address + (uint64_t)y * ptch + (uint64_t)min_x_aligned * 4;
            uint8_t* src = g_master_backbuffer   + (uint64_t)y * ptch + (uint64_t)min_x_aligned * 4;
            if(overlays.count||overlays.badge.count||overlays.selection.active())vram_present_span(min_x_aligned,max_x_aligned,y,overlays);
            // The 5080 shadow is WB RAM read back by publish immediately.
            // Keep small repairs cached instead of streaming them through WC.
            else if(nvidia::damage::active && uint64_t(bw_aligned)*(max_y-min_y+1)<=1024*1024)
                memcpy(dst,src,bw_aligned);
            else memcpy_vram_sse_headless(dst, src, bw_aligned);
        }
    }
    __asm__ volatile("sfence" : : : "memory");
    t3 = rdtsc_val();
    
    g_time_bg_ticks   = t1 - t0;
    g_time_win_ticks  = t2 - t1;
    g_time_vram_ticks = t3 - t2;
    g_snap_bg = g_time_bg_ticks; g_snap_win = g_time_win_ticks; g_snap_rain = g_time_rain_ticks + g_client_render_ticks;
    g_snap_lock = g_time_lock_ticks; g_snap_vram = g_time_vram_ticks;

    // ── Restore backbuffer cursor pixels ────────────────────────────────────
    // (master_backbuffer does not own cursor pixels; VRAM does)
    for(int y=0;y<CURSOR_SPRITE_SIZE;++y){
        int sy=ccy+y-CURSOR_SPRITE_ORIGIN;if(sy<0||sy>=(int)fb->height)continue;
        auto* pixels=(uint32_t*)(g_master_backbuffer+(uint64_t)sy*ptch);
        for(int x=0;x<CURSOR_SPRITE_SIZE;++x){
            int sx=ccx+x-CURSOR_SPRITE_ORIGIN;
            if(sx>=0&&sx<(int)fb->width)pixels[sx]=cursor_save_buf[y*CURSOR_SPRITE_SIZE+x];
        }
    }

    // Each dirty blit can introduce a new outline snapshot. Transition and
    // remember that exact snapshot even when this is not the final dirty rect.
    // Otherwise a later snapshot can leave fragments of this one untracked.
    wm_overlay_present_unlocked(overlays,true);
    __sync_lock_release(&g_vram_lock);
    return do_overlay;
}

// Split the HUD only when the lower band can use the opaque retained path.
// Ordered alpha/shadow scenes already need layer ordering; splitting those
// repeats engine waits and blending without making a retained path eligible.
// These are sequential calls, not recursion into the large compositor frame.
static inline bool wm_compose_dirty(uint32_t min_x,uint32_t max_x,
                                    uint32_t min_y,uint32_t max_y,bool do_overlay=true,
                                    bool present=true) {
    bool split_hud=true;
    if(present&&g_gpu_compose_hook&&min_y<60&&max_y>=60){
        TtyIrqGuard guard;
        for(int i=0;i<g_window_count;++i){
            auto* w=g_window_list[i];
            if(w&&wm_window_shown(w)&&
               (w->maximized||w->premultiplied||w->shadow_enabled)){split_hud=false;break;}
        }
    }else split_hud=false;
    if(split_hud){
        wm_compose_dirty_band(min_x,max_x,min_y,59,false,present);
        uint64_t bg=g_time_bg_ticks,win=g_time_win_ticks,rain=g_time_rain_ticks;
        uint64_t lock=g_time_lock_ticks,vram=g_time_vram_ticks;
        bool result=wm_compose_dirty_band(min_x,max_x,60,max_y,do_overlay,present);
        g_time_bg_ticks+=bg;g_time_win_ticks+=win;g_time_rain_ticks+=rain;
        g_time_lock_ticks+=lock;g_time_vram_ticks+=vram;
        return result;
    }
    return wm_compose_dirty_band(min_x,max_x,min_y,max_y,do_overlay,present);
}

// Shell bands keep their full-row repaint contract without forcing all the
// interior repairs back into separate scene submissions. Their Y ranges are
// disjoint from the exact interior clips, so no alpha pixel is blended twice.
static bool wm_compose_scene_repairs(const VisibleRegion& input){
    if(!fb||!gpu_direct_active()||!g_gpu_compose_hook||
       (g_menu_open&&!wm_retained_menu_ready()))return false;
    static VisibleRegion canonical{},region{};VisibleRect bounds{};
    if(!gpu_scene_repair_region(&canonical,input,{0,0,(int)fb->width,(int)fb->height},&bounds))return false;
    int bottom=fb->height-wm_effective_taskbar_h(),top_end=0,bottom_start=fb->height;
    region.count=0;
    for(unsigned i=0;i<canonical.count;++i){auto r=canonical.rects[i];
        if(r.y1<60&&r.y2>top_end)top_end=r.y2<60?r.y2:60;
        if(r.y2>bottom&&r.y1<bottom_start)bottom_start=r.y1>bottom?r.y1:bottom;
        r=visibility_intersect(r,{0,60,(int)fb->width,bottom});
        if(visibility_valid(r))region.rects[region.count++]=r;
    }
    uint64_t bg=0,win=0,rain=0,lock=0,vram=0;
    auto collect=[&](){bg+=g_time_bg_ticks;win+=g_time_win_ticks;rain+=g_time_rain_ticks;
        lock+=g_time_lock_ticks;vram+=g_time_vram_ticks;};
    if(top_end){wm_compose_dirty(0,fb->width-1,0,top_end-1,false);collect();}
    if(bottom_start<(int)fb->height){wm_compose_dirty(0,fb->width-1,bottom_start,fb->height-1,false);collect();}
    if(region.count){
        if(gpu_direct_active()){
            gpu_animation_damage_bounds(region,&bounds);
            ++g_gpu_perf.scene_repair_batches;g_gpu_perf.scene_repair_rects+=region.count;
            wm_compose_dirty_band(bounds.x1,bounds.x2-1,bounds.y1,bounds.y2-1,false,true,&region);collect();
        }else for(unsigned i=0;i<region.count;++i){
            // A shell-band GPU failure has already restored the CPU master.
            auto r=region.rects[i];wm_compose_dirty(r.x1,r.x2-1,r.y1,r.y2-1,false);collect();
        }
    }
    g_time_bg_ticks=bg;g_time_win_ticks=win;g_time_rain_ticks=rain;
    g_time_lock_ticks=lock;g_time_vram_ticks=vram;
    return true;
}

// Both ordinary retained repairs and a single transition rebase use this same
// ordered traversal. No presentation occurs until repairs and animation finish.
static void wm_compose_retained_repairs(const VisibleRegion& repairs){
    static VisibleRegion scene{};scene.count=0;
    for(unsigned i=0;i<repairs.count;++i)
        if(!wm_repair_retained_foreground(repairs.rects[i]))scene.rects[scene.count++]=repairs.rects[i];
    uint64_t bg=0,win=0,rain=0,lock=0,vram=0;
    auto collect=[&](){bg+=g_time_bg_ticks;win+=g_time_win_ticks;rain+=g_time_rain_ticks;
        lock+=g_time_lock_ticks;vram+=g_time_vram_ticks;};
    if(scene.count){
        if(wm_compose_scene_repairs(scene))collect();
        else for(unsigned i=0;i<scene.count;++i){auto r=scene.rects[i];
            wm_compose_dirty(r.x1,r.x2-1,r.y1,r.y2-1,false);collect();
        }
    }
    g_time_bg_ticks=bg;g_time_win_ticks=win;g_time_rain_ticks=rain;
    g_time_lock_ticks=lock;g_time_vram_ticks=vram;
}

#if GPU_ALPHA_REPAIR_BATCH
static void wm_repaint_deferred_alpha(){
    // Only accepted rectangles skipped their final alpha draw.
    // Recompose those pixels from the bottom up with deferral off.
    static VisibleRegion missing{};
    missing.count=g_deferred_alpha.count;
    for(unsigned i=0;i<missing.count;++i)missing.rects[i]=g_deferred_alpha.rects[i];
    wm_cancel_alpha_repairs();
    g_gpu_perf.alpha_local_rects+=missing.count;
#if GPU_FRAME_DIAGNOSTICS
    GpuCpuPhaseTimer cost(gpu_phase_cost(GpuFrameTimeline::RepairPaint),wm_trace_cpu_cycles);
#endif
    wm_compose_retained_repairs(missing);
}
#endif

#endif // WM_H
