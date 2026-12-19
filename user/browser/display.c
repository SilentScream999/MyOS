// libwpe software view backend. Pixels travel over Wyzar IPC, so this
// backend has no EGL renderer-host descriptor or dynamic loader.
#include "display.h"
#include <xkbcommon/xkbcommon.h>
#include "user/native_platform.h"
#include <wpe/input.h>
#include <wpe/view-backend.h>
#include <stddef.h>

typedef struct {
    struct wpe_view_backend* view;
    BrowserInput send;
    int width,height;
    unsigned frames;
} Display;
static Display display;
static void* create(void* data,struct wpe_view_backend* view){
    Display* d=data;
    d->view=view;
    return d;
}
static void destroy(void* data){((Display*)data)->view=NULL;}
static int renderer_fd(void* data){return -1;}
static void initialize(void* data){
    Display* d=data;
    wpe_view_backend_dispatch_set_size(d->view,d->width,d->height);
    wpe_view_backend_add_activity_state(d->view,wpe_view_activity_state_visible|wpe_view_activity_state_in_window);
}
static void resized(void* data,uint32_t width,uint32_t height){
    Display* d=data;
    d->width=width;
    d->height=height;
}
static void displayed(void* data){((Display*)data)->frames++;}
// Wyzar delivers translated keys, not physical scan codes.
static const struct {unsigned native; xkb_keysym_t sym;} keys[]={
    {0x204b,XKB_KEY_Page_Up},{0x204e,XKB_KEY_Page_Down},
    {0x1041,XKB_KEY_Up},{0x1042,XKB_KEY_Down},{0x1043,XKB_KEY_Right},{0x1044,XKB_KEY_Left},
    {0x1100,XKB_KEY_Home},{0x1101,XKB_KEY_End},{8,XKB_KEY_BackSpace},{9,XKB_KEY_Tab},
    {13,XKB_KEY_Return},{10,XKB_KEY_Return},{27,XKB_KEY_Escape},{127,XKB_KEY_Delete}
};
static xkb_keysym_t symbol(unsigned key){
    for(unsigned i=0;i<sizeof(keys)/sizeof(keys[0]);++i)if(key==keys[i].native)return keys[i].sym;
    return key<256?xkb_utf32_to_keysym(key):XKB_KEY_NoSymbol;
}
static unsigned native_key(xkb_keysym_t sym){
    for(unsigned i=0;i<sizeof(keys)/sizeof(keys[0]);++i)if(sym==keys[i].sym)return keys[i].native;
    return xkb_keysym_to_utf32(sym);
}
static void keyboard(void* data,struct wpe_input_keyboard_event* e){
    if(e->pressed)((Display*)data)->send(5,0,0,native_key(e->key_code),e->modifiers,0);
}
static void pointer(void* data,struct wpe_input_pointer_event* e){
    unsigned type=e->type==wpe_input_pointer_event_type_motion?3:e->state?1:2;
    ((Display*)data)->send(type,e->x,e->y,e->button,e->modifiers,0);
}
static void axis(void* data,struct wpe_input_axis_event* e){
    ((Display*)data)->send(4,e->x,e->y,0,e->modifiers,e->value);
}
void browser_display_init(int w,int h,BrowserInput send){
    static struct wpe_view_backend_interface platform={create,destroy,initialize,renderer_fd};
    static const struct wpe_view_backend_client client={resized,displayed};
    static const struct wpe_view_backend_input_client input={keyboard,pointer,axis};
    display=(Display){.send=send,.width=w,.height=h};
    struct wpe_view_backend* view=wpe_view_backend_create_with_backend_interface(&platform,&display);
    wpe_view_backend_set_backend_client(view,&client,&display);
    wpe_view_backend_set_input_client(view,&input,&display);
    wpe_view_backend_initialize(view);
}
void browser_display_resize(int w,int h){
    if(w!=display.width||h!=display.height)wpe_view_backend_dispatch_set_size(display.view,w,h);
}
void browser_display_input(unsigned type,int x,int y,unsigned key,unsigned mods,int delta){
    uint32_t now=native_monotonic_ms();
    if(type==5){
        xkb_keysym_t sym=symbol(key);
        if(!sym){display.send(type,x,y,key,mods,delta);return;}
        struct wpe_input_keyboard_event e={now,sym,0,true,mods};
        wpe_view_backend_dispatch_keyboard_event(display.view,&e);
    }else if(type==4){
        struct wpe_input_axis_event e={wpe_input_axis_event_type_motion,now,x,y,0,delta,mods};
        wpe_view_backend_dispatch_axis_event(display.view,&e);
    }else if(type>=1&&type<=3){
        struct wpe_input_pointer_event e={type==3?wpe_input_pointer_event_type_motion:
            wpe_input_pointer_event_type_button,now,x,y,key,type==1,mods};
        wpe_view_backend_dispatch_pointer_event(display.view,&e);
    }else display.send(type,x,y,key,mods,delta);
}
void browser_display_present(void){wpe_view_backend_dispatch_frame_displayed(display.view);}
unsigned browser_display_frames(void){return display.frames;}
void browser_display_close(void){
    if(display.view)wpe_view_backend_destroy(display.view);
}
