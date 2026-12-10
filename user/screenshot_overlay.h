#include "snip_selection.h"
static uint64_t overlay_window;
static NativeSurface overlay_surface{};
static bool snip_mode=false,overlay_visible=false,shortcut_launch=false;
static uint64_t dim_done;
static SnipRect snip_selected{},painted_selection{};
static SnipRect snip_hint(){int w=overlay_surface.w-24;if(w>420)w=420;return {(overlay_surface.w-w)/2,16,w,38};}
static bool snip_outline_pending(){return snip_selected.x!=painted_selection.x||snip_selected.y!=painted_selection.y||
    snip_selected.w!=painted_selection.w||snip_selected.h!=painted_selection.h;}
static bool snip_publish_outline(){
    auto r=snip_selected,h=snip_hint();
    SelectionOutline outline{r.x,r.y,r.w,r.h,h.x,h.y,h.w,h.h};
    if(native_desktop(overlay_window,SNIP_SET_SELECTION,&outline,0,sizeof(outline))==(uint64_t)-1)return false;
    painted_selection=snip_selected;return true;
}
static void finish_snip(bool accepted,bool focus=true){
    if(!accepted)native_desktop(0,SNIP_TAKE_REQUEST);
    if(overlay_window)native_call(202,overlay_window);overlay_window=0;overlay_surface={};overlay_visible=false;
    snip_mode=false;dragging=false;
    native_desktop(window,CAPTURE_RELEASE);
    if(accepted){selection={snip_selected.x,snip_selected.y,snip_selected.w,snip_selected.h};
        has_picture=true;preview_pending=true;preview_row=0;note("Region captured. Choose Save PNG to save it.");}
    else{selection={};note("Selection cancelled.");}
    if(!accepted&&shortcut_launch){exiting=true;return;}
    shortcut_launch=false;
    native_desktop(window,SNIP_SHOW_WINDOW,nullptr,focus?0:2);dirty=true;
}
static void overlay_prepare(){
    if(!overlay_window){
        overlay_window=native_desktop(window,SNIP_CREATE_OVERLAY);
        if(!overlay_window||overlay_window==(uint64_t)-1){overlay_window=0;finish_snip(false);note("Could not open the selection overlay.");return;}
        overlay_surface={(uint32_t*)native_call(203,overlay_window),(int)desktop.width,(int)desktop.height};dim_done=0;
        if(!overlay_surface.pixels||overlay_surface.pixels==(uint32_t*)-1){finish_snip(false);return;}
    }
    uint64_t total=(uint64_t)desktop.width*desktop.height,end=dim_done+16384;if(end>total)end=total;
    for(;dim_done<end;++dim_done)overlay_surface.pixels[dim_done]=snip_dim(pixels[dim_done]);
    if(end==total){
        auto r=snip_hint();overlay_surface.rect(r.x,r.y,r.w,r.h,0xff242032);
        overlay_surface.centered_text(r.x,r.y,r.w,r.h,"Drag to select a region | Esc to cancel",0xffeee8fa,12);
        snip_selected=painted_selection={};dragging=false;
        if(!snip_publish_outline()){finish_snip(false);note("Could not prepare the selection outline.");return;}
        native_desktop(overlay_window,SNIP_SHOW_WINDOW);overlay_visible=true;
    }
}
static void overlay_work(){
    if(!snip_mode||job!=IDLE)return;
    if(!overlay_visible){overlay_prepare();return;}
    if(native_desktop(overlay_window,SNIP_SHOW_WINDOW,nullptr,1)!=1){finish_snip(false,false);return;}
    // Publish one immutable rectangle. The visible capture stays untouched;
    // the compositor repairs both perimeters and presents the complete outline.
    if(snip_outline_pending()&&!snip_publish_outline()){
        finish_snip(false);note("Could not update the selection outline.");
    }
}
static void overlay_event(const NativeEvent& e){
    if(e.type==7||(e.type==5&&e.key==27)||(e.type==1&&e.key==2)){finish_snip(false);return;}
    if(e.type==1&&e.key==1){drag_x=e.x;drag_y=e.y;snip_selected={};dragging=true;}
    if((e.type==3||e.type==2)&&dragging){
        snip_selected=snip_region(drag_x,drag_y,e.x,e.y,overlay_surface.w,overlay_surface.h);
        if(e.type==2){dragging=false;if(snip_selected.w&&snip_selected.h)finish_snip(true);}
    }
}
