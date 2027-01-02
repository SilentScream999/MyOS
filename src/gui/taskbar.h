#ifndef WYZAR_TASKBAR_H
#define WYZAR_TASKBAR_H
#include "taskbar_layout.h"
#include "wifi_picker.h"
#include "shell_flyout_layout.h"
static_assert(MAX_WINDOWS==TASKBAR_MAX_WINDOWS);

// The desktop selector occupies its own slot between Start and running apps.
static FlyoutRect wm_desktop_button(){
    auto start=wm_start_button_rect();
    int h=start.y2-start.y1;
    return {start.x2+flyout_max(3,h/6),start.y1,h*3/2,h};
}
struct TaskbarSnapshot {
    Window* windows[MAX_WINDOWS];
    int count;
    TaskbarLayout layout;
};
static TaskbarSnapshot wm_taskbar_snapshot() {
    TtyIrqGuard guard;
    TaskbarSnapshot snapshot{};
    TaskbarEntry entries[MAX_WINDOWS]{};
    for(int i=0;i<g_window_count;++i){
        Window* win=g_window_list[i];
        if(!wm_workspace_member(win))continue;
        const char* application=win->is_system?nullptr:win->executable;
        Task* task=g_task_list;
        if(task&&!win->is_system)do{
            if(task->pid==win->owner_pid){if(task->console_host)application=task->launch_target;break;}
            task=task->next;
        }while(task!=g_task_list);
        int at=snapshot.count++;
        snapshot.windows[at]=win;
        entries[at]={application,!win->minimized&&win->id==g_focused_win_id};
    }
    auto desk=wm_desktop_button();
    snapshot.layout=taskbar_layout(entries,snapshot.count,desk.x+desk.w+(10*fb->height)/1080,
                                  (int)fb->width-wm_tray_w()-14,g_wbtn_w,(4*fb->height)/1080);
    return snapshot;
}
static int g_taskbar_group_id=0,g_taskbar_first=0,g_taskbar_anchor=0;
// Popup mode: 0 closed, 1 overflow, 2 group, 3 volume, 4 battery, 5 Wi-Fi,
// 6 Quick Settings, 7 Alt+Tab, 8 Task View, 9 Notifications.
static int g_taskbar_popup=0;
static bool g_volume_drag=false;
static int g_quick_selected=0,g_bar_focus=-1;
static int wm_bar_count(const TaskbarLayout& l){return 4+l.shown+(l.overflow_width?1:0);}
static FlyoutRect wm_bar_target(const TaskbarLayout& l,int i){
    auto start=wm_start_button_rect();
    auto r=wm_desktop_button();
    int n=wm_bar_count(l),clock=(int)fb->width-6-wm_clock_width();
    if(i<=0||i>=n)return {start.x1,start.y1,start.x2-start.x1,r.h};
    if(i==1)return r;
    if(i==n-1)return {clock,r.y,(int)fb->width-clock-2,r.h};
    if(i==n-2)return {wm_volume_tray_x(),r.y,clock-wm_volume_tray_x(),r.h};
    if(i==l.shown+2)return {l.overflow_x,r.y,l.overflow_width,r.h};
    return {l.start+(i-2)*(l.width+l.gap),r.y,l.width,r.h};
}
static void wm_bar_select(int i){
    g_bar_focus=i;
    wm_dirty_add(0,fb->width-1,fb->height-g_taskbar_h,fb->height-1);
    g_needs_refresh=true;
}
static void (*g_quick_open_settings)()=nullptr;
// Small in-memory notification history only for real state changes.
static const char* g_quick_notices[3]{};
static void wm_quick_notice(const char* message);
static int wm_quick_rows(){return battery::value.detected?6:5;}
static WinKeyTap* g_last_mod_tap=nullptr,*g_alt_tab_source=nullptr;
static int g_view_ids[MAX_WINDOWS]{},g_view_count=0,g_view_selected=0;
static unsigned g_view_desktop=0;
static unsigned wm_desktop_first(){
    // Keep the last set full even when only one more desktop was added.
    if(g_workspace_count<=4)return 0;
    unsigned page=g_view_desktop/4*4;
    return page+4>g_workspace_count?g_workspace_count-4:page;
}
static bool g_view_on_desktops=false;
static int wm_switch_count(){return g_taskbar_popup==7?(int)g_alt_tab_count:g_view_count;}
static int wm_switch_selected(){return g_taskbar_popup==7?g_alt_tab_index:g_view_selected;}
static int wm_switch_id(int index){
    if(index<0||index>=wm_switch_count())return 0;
    return g_taskbar_popup==7?g_alt_tab_ids[index]:g_view_ids[index];
}
static TaskViewLayout wm_switch_layout(){
    return task_view_layout(fb->width,fb->height,g_taskbar_h,g_font_scale_100,wm_switch_count(),g_taskbar_popup==8);
}
static int wm_switch_first(const TaskViewLayout& l){
    return wm_switch_selected()<0?0:(wm_switch_selected()/l.capacity)*l.capacity;
}
static int wm_quick_scale(int pixels){return (pixels*g_font_scale_100+50)/100;}

static uint64_t g_taskbar_popup_revision=1;
static uint64_t g_taskbar_popup_renders=0,g_taskbar_popup_reuses=0;
struct TaskbarPopup {
    int ids[MAX_WINDOWS],count,x,y,w,h,rows;
};
static TaskbarPopup wm_taskbar_panel(const TaskbarSnapshot& snapshot) {
    TaskbarPopup panel{};
    if(g_taskbar_popup==7||g_taskbar_popup==8){
        auto l=wm_switch_layout();
        panel.x=l.panel.x;panel.y=l.panel.y;panel.w=l.panel.w;panel.h=l.panel.h;
        panel.count=1;return panel;
    }
    if(g_taskbar_popup>=3){
        auto volume=volume_popup_layout(fb->width,fb->height,g_taskbar_h,g_taskbar_anchor);
        panel.x=volume.x;panel.y=volume.y;panel.w=volume.w;panel.h=volume.h;
        if(g_taskbar_popup==5){int add=24+wm_picker.extra();panel.y-=add;panel.h+=add;}
        if(g_taskbar_popup==6){
            auto q=quick_flyout(fb->width,fb->height,g_taskbar_h,g_font_scale_100,battery::value.detected);
            panel.x=q.panel.x;panel.y=q.panel.y;panel.w=q.panel.w;panel.h=q.panel.h;
        }
        if(g_taskbar_popup==9){
            panel.w=flyout_min(wm_quick_scale(355),(int)fb->width-12);
            panel.h=flyout_min(wm_quick_scale(204),(int)fb->height-g_taskbar_h-12);
            panel.x=fb->width-panel.w-8;panel.y=fb->height-g_taskbar_h-panel.h-8;
        }
        panel.count=1;return panel; // Nonempty opaque panel participates in retained cutouts.
    }
    const auto& layout=snapshot.layout;
    int group=-1;
    if(g_taskbar_popup==2)for(int i=0;i<snapshot.count;++i)
        if(snapshot.windows[i]->id==g_taskbar_group_id)group=layout.membership[i];
    if(g_taskbar_popup==1){
        for(int i=layout.shown;i<layout.count;++i)panel.ids[panel.count++]=snapshot.windows[layout.groups[i].representative]->id;
    }else if(group>=0){
        for(int i=0;i<snapshot.count;++i)if(layout.membership[i]==group)panel.ids[panel.count++]=snapshot.windows[i]->id;
    }
    panel.w=300;if(panel.w>(int)fb->width-12)panel.w=fb->width-12;
    panel.rows=((int)fb->height-g_taskbar_h-52)/32;
    if(panel.rows>panel.count)panel.rows=panel.count;
    if(panel.rows<0)panel.rows=0;
    panel.h=40+panel.rows*32;
    panel.x=g_taskbar_anchor;
    if(panel.x+panel.w>(int)fb->width-6)panel.x=fb->width-panel.w-6;
    if(panel.x<6)panel.x=6;
    panel.y=fb->height-g_taskbar_h-panel.h-4;
    return panel;
}
static VisibleRect wm_last_taskbar_panel{};
static void wm_taskbar_damage(bool full=true) {
    ++g_taskbar_popup_revision;
    if(!fb)return;
    // Repair the old footprint even if the popup has already closed,
    // changed modes or shrunk (Wi-Fi). Keep the tray independent.
    if(full && nvidia::damage::active){
        auto old=wm_last_taskbar_panel;
        if(visibility_valid(old))wm_dirty_add(old.x1,old.x2-1,old.y1,old.y2-1);
        wm_last_taskbar_panel={};
        wm_dirty_add(0,fb->width-1,fb->height-g_taskbar_h,fb->height-1);
        if(!g_taskbar_popup){g_needs_refresh=true;return;}
        full=false;
    }
    if(full)wm_dirty_add(0,fb->width-1,0,fb->height-1);
    else{
        auto snapshot=wm_taskbar_snapshot();auto panel=wm_taskbar_panel(snapshot);
        wm_dirty_add(panel.x,panel.x+panel.w-1,panel.y,panel.y+panel.h-1);
    }
    g_needs_refresh=true;
}
static void wm_quick_notice(const char* message){
    if(!message||message==g_quick_notices[0])return;
    for(int i=2;i>0;--i)g_quick_notices[i]=g_quick_notices[i-1];
    g_quick_notices[0]=message;
    if(g_taskbar_popup==9)wm_taskbar_damage(false);
}
static void wm_taskbar_close() {
    if(g_bar_focus>=0)wm_bar_select(-1);
    if(!g_taskbar_popup)return;
    if(g_taskbar_popup==5)wm_picker.dismiss(g_tick_count);
    if(g_taskbar_popup==7){g_alt_tab_count=0;g_alt_tab_index=-1;g_alt_tab_source=nullptr;}
    if(g_taskbar_popup==8){g_view_count=0;g_view_selected=0;g_view_on_desktops=false;}
    g_taskbar_popup=0;g_taskbar_first=0;g_volume_drag=false;wm_taskbar_damage();
}
static bool wm_taskbar_escape(char c,uint32_t mods) {
    if(c!=27||mods||!g_taskbar_popup)return false;
    wm_taskbar_close();return true;
}
static void wm_taskbar_open(int mode,int id,int x) {
    if(g_taskbar_popup==5)wm_picker.dismiss(g_tick_count);
    wm_menu_close();wm_clipboard_close();
    g_taskbar_popup=mode;g_taskbar_group_id=id;g_taskbar_anchor=x;g_taskbar_first=0;g_quick_selected=0;
    if(mode==5){
        auto& p=wm_picker;
        p.startup=false;
        if(!p.owner&&!p.awaiting&&!p.submit&&!wm_wifi_status.selected){
            if(!p.scan_pending)p.retried=false;
            p.preview=p.count!=0;p.expired=false;p.scan_pending=true;p.note=nullptr;
        }
    }
    wm_taskbar_damage();
}
static void wm_switch_activate(int id){
    wm_taskbar_close();
    for(int i=0;i<g_window_count;++i)
        if(wm_workspace_member(g_window_list[i])&&g_window_list[i]->id==id){wm_raise_window(i);return;}
}
static void wm_task_view_open(){
    if(!fb||g_snip_owner||g_snip_requested)return;
    wm_relative_release();wm_taskbar_close();wm_menu_close();wm_clipboard_close();
    g_view_count=0;g_view_selected=0;g_view_desktop=g_desktop_workspace;
    for(int z=g_window_count-1;z>=0;--z){
        auto* win=g_window_list[g_window_order[z]];
        if(!wm_workspace_member(win)||win->snip_overlay)continue;
        if(win->id==g_focused_win_id)g_view_selected=g_view_count;
        g_view_ids[g_view_count++]=win->id;
    }
    g_view_on_desktops=!g_view_count;
    wm_taskbar_open(8,0,0);
}
static void wm_task_switch_modifiers(WinKeyTap& tap,uint32_t mods){
    g_last_mod_tap=&tap;
    if(g_taskbar_popup==7&&g_alt_tab_source==&tap&&!(mods&WIN_MOD_ALT)){
        TtyIrqGuard guard;wm_switch_activate(wm_switch_id(g_alt_tab_index));
    }
}
static void wm_remove_desktop(unsigned removed){
    TtyIrqGuard guard;
    if(g_workspace_count<=1||removed>=g_workspace_count||g_snip_owner||g_snip_requested)return;
    // Closing a desktop changes membership only. The previous desktop takes
    // its windows, or the next one when closing desktop 1.
    wm_taskbar_close();
    auto remap=[&](unsigned id){return id>=removed&&id?id-1:id;};
    for(int i=0;i<g_window_count;++i){
        auto* win=g_window_list[i];
        if(win)win->workspace=remap(win->workspace);
    }
    --g_workspace_count;
    g_desktop_workspace=remap(g_desktop_workspace);
    g_alt_tab_count=0;g_alt_tab_index=-1;
    if(!wm_window_shown(wm_find_window(g_focused_win_id))){
        g_focused_win_id=-1;
        for(int i=g_window_count-1;i>=0;--i){
            auto* win=g_window_list[g_window_order[i]];
            if(wm_window_shown(win)){g_focused_win_id=win->id;break;}
        }
    }
    wm_dirty_add(0,fb->width-1,0,fb->height-1);
    g_needs_refresh=true;
    wm_task_view_open();
}
static void wm_new_desktop(bool pointer=false){
    TtyIrqGuard guard;
    if(g_workspace_count>=WM_DESKTOP_LIMIT||g_snip_owner||g_snip_requested||(!pointer&&g_mouse_buttons))return;
    unsigned next=g_workspace_count++;
    if(!wm_switch_workspace(next,pointer))--g_workspace_count;
}
static bool wm_task_switch_shortcut(char c,uint32_t mods,bool repeat,uint32_t usage){
    if(mods==(WIN_MOD_GUI|WIN_MOD_CTRL)&&usage==0x07){
        if(!repeat)wm_new_desktop();
        return true;
    }
    if(c=='\t'&&(mods==WIN_MOD_ALT||mods==(WIN_MOD_ALT|WIN_MOD_SHIFT))){
        if(repeat||g_mouse_buttons||g_snip_owner||g_snip_requested)return true;
        TtyIrqGuard guard;
        if(g_taskbar_popup!=7){
            wm_relative_release();wm_taskbar_close();wm_menu_close();wm_clipboard_close();
            g_alt_tab_index=-1;g_alt_tab_count=0;
            for(int z=g_window_count-1;z>=0;--z){
                auto* win=g_window_list[g_window_order[z]];
                if(!wm_workspace_member(win)||win->snip_overlay)continue;
                if(win->id==g_focused_win_id)g_alt_tab_index=(int)g_alt_tab_count;
                g_alt_tab_ids[g_alt_tab_count++]=win->id;
            }
            if(!g_alt_tab_count)return true;
            g_alt_tab_source=g_last_mod_tap;
            wm_taskbar_open(7,0,0);
        }
        int step=(mods&WIN_MOD_SHIFT)?-1:1;
        for(unsigned n=0;n<g_alt_tab_count;++n){
            if(g_alt_tab_index<0)g_alt_tab_index=step>0?0:(int)g_alt_tab_count-1;
            else g_alt_tab_index=(g_alt_tab_index+step+(int)g_alt_tab_count)%(int)g_alt_tab_count;
            auto* win=wm_find_window(wm_switch_id(g_alt_tab_index));
            if(wm_workspace_member(win))break;
        }
        wm_taskbar_damage(false);return true;
    }
    if(c=='\t'&&mods==WIN_MOD_GUI){
        if(!repeat&&!g_mouse_buttons){
            TtyIrqGuard guard;
            if(g_taskbar_popup==8)wm_taskbar_close();else wm_task_view_open();
        }
        return true;
    }
    if(g_taskbar_popup==7){
        if(c==27){wm_taskbar_close();return true;}
        if(!(mods&WIN_MOD_ALT))return false;
        return true;
    }
    if(g_taskbar_popup!=8||mods&(WIN_MOD_GUI|WIN_MOD_ALT|WIN_MOD_CTRL))return false;
    if(c==27){wm_taskbar_close();return true;}
    if(c=='\t'){
        if(g_view_count)g_view_on_desktops=!g_view_on_desktops;
        wm_taskbar_damage(false);return true;
    }
    if(c=='\r'||c=='\n'||c==' '){
        if(!repeat){
            if(g_view_on_desktops){wm_switch_workspace(g_view_desktop);wm_taskbar_close();}
            else wm_switch_activate(wm_switch_id(g_view_selected));
        }
        return true;
    }
    if(usage>=0x4f&&usage<=0x52){
        if(g_view_on_desktops){
            if(usage==0x4f)g_view_desktop=(g_view_desktop+1)%g_workspace_count;
            else if(usage==0x50)g_view_desktop=(g_view_desktop+g_workspace_count-1)%g_workspace_count;
            else if(usage==0x52&&g_view_count)g_view_on_desktops=false;
        }else if(g_view_count){
            auto l=wm_switch_layout();
            int next=g_view_selected+(usage==0x4f?1:usage==0x50?-1:usage==0x51?l.columns:-l.columns);
            if(usage==0x51&&next>=g_view_count)g_view_on_desktops=true;
            else g_view_selected=flyout_max(0,flyout_min(g_view_count-1,next));
        }
        wm_taskbar_damage(false);return true;
    }
    return true;
}
static void wm_quick_volume(int percent){
    g_audio_mixer.percent(flyout_max(0,flyout_min(100,percent)));
    g_audio_mixer.mute(0);
}
static void wm_quick_action(int row,bool pointer=false){
    (void)pointer;
    if(row==0){
        if(wm_wifi_present)wm_taskbar_open(5,0,wm_wifi_tray_x());
        else if(wm_open_ethernet_settings){wm_taskbar_close();wm_open_ethernet_settings();}
    }else if(row==1)g_audio_mixer.mute(2);
    else if(row==2){wm_taskbar_close();wm_menu_open();wm_menu_show_power(true,true);}
    else if(row==3){wm_taskbar_close();if(g_quick_open_settings)g_quick_open_settings();}
    else if(row==4)g_audio_mixer.mute(2);
    else if(row==5&&battery::value.detected)wm_taskbar_open(4,0,wm_battery_tray_x());
}
static bool wm_quick_key(char c,uint32_t mods,bool repeat,uint32_t usage){
    if(g_taskbar_popup!=6&&g_taskbar_popup!=9)return false;
    if(mods&(WIN_MOD_GUI|WIN_MOD_ALT|WIN_MOD_CTRL))return false;
    if(c==27){wm_taskbar_close();return true;}
    if(g_taskbar_popup==9){
        int n=1;while(n<3&&g_quick_notices[n])++n;
        if(c==9||(usage>=0x4f&&usage<=0x52)){
            int step=(mods&2)||usage==0x50||usage==0x52?-1:1;
            g_quick_selected=(g_quick_selected+n+step)%n;wm_taskbar_damage(false);
        }else if(c==13||c==10||c==' ')wm_taskbar_close();
        return true;
    }
    if(g_quick_selected==4&&(usage==0x4f||usage==0x50||usage==0x4a||usage==0x4d)){
        wm_quick_volume(usage==0x4a?0:usage==0x4d?100:(int)g_audio_mixer.value.percent+(usage==0x4f?5:-5));return true;
    }
    if(c=='\t'||usage==0x51||usage==0x52||usage==0x4f||usage==0x50){
        int step=((mods&WIN_MOD_SHIFT)||usage==0x52||usage==0x50)?-1:1;
        g_quick_selected=(g_quick_selected+wm_quick_rows()+step)%wm_quick_rows();
        wm_taskbar_damage(false);return true;
    }
    if(c=='\r'||c=='\n'||c==' '){if(!repeat)wm_quick_action(g_quick_selected);return true;}
    return true;
}
static void wm_taskbar_activate(int id) {
    for(int i=0;i<g_window_count;++i)if(g_window_list[i]->id==id){wm_raise_window(i);return;}
}
static void wm_taskbar_click_bar(int x) {
    TtyIrqGuard guard;
    if(x>=(int)fb->width-6-wm_clock_width()){
        if(g_taskbar_popup==9)wm_taskbar_close();else wm_taskbar_open(9,0,fb->width-6);return;
    }
    int first=wm_volume_tray_x()-g_taskbar_h*((battery::value.detected?1:0)+(wm_wifi_present?1:0)+(wm_ethernet_connected?1:0));
    if(x>=first){
        if(g_taskbar_popup==6)wm_taskbar_close();else wm_taskbar_open(6,0,fb->width-6);return;
    }
    if(wm_desktop_button().contains(x,g_mouse_y)){
        if(g_taskbar_popup==8)wm_taskbar_close();else wm_task_view_open();return;
    }
    auto snapshot=wm_taskbar_snapshot();const auto& layout=snapshot.layout;
    if(layout.overflow_width&&x>=layout.overflow_x&&x<layout.overflow_x+layout.overflow_width){
        if(g_taskbar_popup==1)wm_taskbar_close();else wm_taskbar_open(1,0,layout.overflow_x);
        return;
    }
    for(int group=0;group<layout.shown;++group){
        int left=layout.start+group*(layout.width+layout.gap);
        if(x<left||x>=left+layout.width)continue;
        Window* win=snapshot.windows[layout.groups[group].representative];
        if(layout.groups[group].count>1){
            if(g_taskbar_popup==2&&g_taskbar_group_id==win->id)wm_taskbar_close();
            else wm_taskbar_open(2,win->id,left);
        }else{
            wm_taskbar_close();
            for(int i=0;i<g_window_count;++i)if(g_window_list[i]==win){
                if(win->id==g_focused_win_id&&!win->minimized)wm_minimize_window(i);else wm_raise_window(i);
                break;
            }
        }
        return;
    }
    wm_taskbar_close();
}
static bool wm_taskbar_popup_click(int x,int y) {
    if(!g_taskbar_popup)return false;
    if(y>=(int)fb->height-(int)g_taskbar_h)return false;
    TtyIrqGuard guard;
    auto snapshot=wm_taskbar_snapshot();auto panel=wm_taskbar_panel(snapshot);
    if(x<panel.x||x>=panel.x+panel.w||y<panel.y||y>=panel.y+panel.h){
        bool modal=g_taskbar_popup==7||g_taskbar_popup==8;
        wm_taskbar_close();return modal;
    }
    if(g_taskbar_popup==7||g_taskbar_popup==8){
        auto l=wm_switch_layout();
        int card=l.card_hit(x,y),desk=l.desktop_hit(x,y);
        if(l.overview){
            if(l.desktop_control(0).contains(x,y)){wm_new_desktop(true);return true;}
            if(g_workspace_count>4){
                for(int dir=-1;dir<=1;dir+=2)if(l.desktop_control(dir).contains(x,y)){
                    unsigned first=wm_desktop_first();
                    if(dir<0&&first)g_view_desktop=first-1;
                    else if(dir>0&&first+4<g_workspace_count)g_view_desktop=first+4;
                    else return true;
                    g_view_on_desktops=true;wm_taskbar_damage(false);return true;
                }
            }
        }
        if(card>=0){int id=wm_switch_id(wm_switch_first(l)+card);if(id)wm_switch_activate(id);}
        else if(desk>=0&&wm_desktop_first()+desk<g_workspace_count){
            unsigned id=wm_desktop_first()+desk;
            if(g_workspace_count>1&&l.desktop_close(desk).contains(x,y))wm_remove_desktop(id);
            else {wm_switch_workspace(id,true);wm_taskbar_close();}
        }
        return true;
    }
    if(g_taskbar_popup==9)return true;
    if(g_taskbar_popup==5){
        if(wm_picker.submit&&!wm_picker.preview)return true;
        if(y>=panel.y&&y<panel.y+38&&x>=panel.x+panel.w-84&&wm_wifi_status.available){
            wm_picker_close();wm_taskbar_damage();
            wm_picker.scan_pending=wm_wifi_status.state==NET_WIFI_SESSION_DISABLED;
            if(wm_enable_wifi)wm_enable_wifi(wm_picker.scan_pending);
            return true;
        }
        if(wm_picker.submit){
            int cancel_y=panel.y+wm_picker.extra()+78;
            if(y>=cancel_y&&y<cancel_y+28&&x>=panel.x+8&&x<panel.x+panel.w-8){
                wm_picker_close();wm_taskbar_close();
            }
            return true;
        }
        int top=panel.y+74;
        if(y>=top&&y<top+(int)wm_picker.rows()*32){
            if(wm_picker.scan_pending&&wm_wifi_status.busy)return true;
            wm_picker.choose(wm_picker.first+(y-top)/32,g_tick_count);wm_taskbar_damage();return true;
        }
        int bottom=panel.y+wm_picker.extra();
        if(wm_picker.selected>=0&&wm_picker.using_saved()&&y>=bottom&&y<bottom+31){
            wm_picker.change_password(g_tick_count);wm_taskbar_damage();return true;
        }
        if(wm_picker.selected>=0&&wm_picker.policy&&y>=bottom-28&&y<bottom){
            wm_picker.policy=wm_picker.policy==WIFI_AUTOMATIC?WIFI_MANUAL:WIFI_AUTOMATIC;
            wm_taskbar_damage();return true;
        }
        if(wm_picker.selected>=0&&y>=bottom+36&&y<bottom+70){
            if(x>=panel.x+panel.w/2)wm_picker.input(13,g_tick_count);
            else {wm_picker.erase();wm_picker.selected=-1;wm_picker.note="Choose a network";}
            wm_taskbar_damage();return true;
        }
        if(y>=bottom+110&&y<bottom+138&&x>=panel.x+8&&x<panel.x+panel.w-8){if(wm_picker.owner)wm_picker_close();if(wm_open_wifi_settings)wm_open_wifi_settings();wm_taskbar_close();}
        else if(y>=bottom+78&&y<bottom+106&&x>=panel.x+8&&x<panel.x+panel.w-8){
            if(!wm_wifi_status.available||wm_wifi_status.state==NET_WIFI_SESSION_DISABLED)return true;
            if(wm_picker.owner&&wm_picker.count&&!wm_picker.refreshing&&!wm_picker.preview){
                wm_picker_close();wm_picker.scan_pending=true;wm_taskbar_damage();
            }else if(wm_wifi_status.busy||wm_picker.owner||wm_wifi_status.selected){
                if(!wm_picker.owner&&wm_disconnect_wifi)wm_disconnect_wifi();
                wm_picker_close();wm_taskbar_close();
            }else{
                wm_picker.reset();wm_picker.scan_pending=true;
                wm_taskbar_damage();
            }
        }
        return true;
    }
    if(g_taskbar_popup==6){
        auto q=quick_flyout(fb->width,fb->height,g_taskbar_h,g_font_scale_100,battery::value.detected);
        int hit=q.hit(x,y);
        if(hit>=0&&hit<wm_quick_rows()){
            g_quick_selected=hit;
            if(hit==4&&x>=q.rail_left()-q.px(8)&&x<=q.rail_right()+q.px(8)){
                g_volume_drag=true;wm_quick_volume(q.percent(x));
            }else wm_quick_action(hit,true);
            if(g_taskbar_popup==6)wm_taskbar_damage(false);
        }
        return true;
    }
    if(g_taskbar_popup==4)return true;
    if(g_taskbar_popup==3){
        VolumePopupLayout volume{panel.x,panel.y,panel.w,panel.h};
        if(y>=volume.slider_y()-20&&y<=volume.slider_y()+20){
            if(x<panel.x+52)g_audio_mixer.mute(2);
            else {g_volume_drag=true;g_audio_mixer.percent(volume.percent(x));g_audio_mixer.mute(0);}
        }
        return true;
    }
    int row=(y-panel.y-36)/32;
    if(y<panel.y+36||row>=panel.rows)return true;
    int selected=g_taskbar_first+row;
    if(selected>=panel.count)return true;
    int id=panel.ids[selected];
    if(g_taskbar_popup==1){
        for(int i=0;i<snapshot.count;++i)if(snapshot.windows[i]->id==id){
            if(snapshot.layout.groups[snapshot.layout.membership[i]].count>1){wm_taskbar_open(2,id,panel.x);return true;}
            break;
        }
    }
    wm_taskbar_close();wm_taskbar_activate(id);return true;
}
// Re-evaluate the network rows and trailing controls after every scan.
static FlyoutRect wm_wifi_target(const TaskbarPopup& p,int i){
    int y=p.y+wm_picker.extra();
    if(wm_picker.selected>=0){
        if(i==1)return {p.x+p.w/2,y+36,p.w/2-12,34};
        if(i==2)return {p.x+12,y+36,p.w/2-12,34};
        if(i==3)return {p.x+10,y-28,p.w-20,28};
        return {p.x+10,y,p.w-20,31};
    }
    if(i<(int)wm_picker.count)return {p.x+8,p.y+74+(i-(int)wm_picker.first)*32,p.w-16,31};
    switch(i-wm_picker.count){
    case 0:return {p.x+8,y+78,p.w-16,28};
    case 1:return {p.x+8,y+110,p.w-16,28};
    default:return {p.x+p.w-84,p.y+3,80,32};
    }
}
static bool wm_bar_key(char c,uint32_t mods,bool repeat,uint32_t usage){
    if(!fb||!g_desktop_ready)return false;
    if((mods==WIN_MOD_GUI&&(c=='t'||c=='T'))||(mods==(WIN_MOD_CTRL|WIN_MOD_ALT)&&c==' ')||
       (c==9&&!(mods&~WIN_MOD_SHIFT)&&g_focused_win_id<0&&g_bar_focus<0&&!g_menu_open&&!g_taskbar_popup&&!g_clipboard_open)){
        if(!repeat){
            wm_relative_release();wm_menu_close();wm_clipboard_close();wm_taskbar_close();wm_bar_select(0);
        }
        return true;
    }
    if(mods&(WIN_MOD_GUI|WIN_MOD_CTRL|WIN_MOD_ALT)){
        if(g_bar_focus>=0)wm_bar_select(-1);
        return false;
    }
    bool move=c==9||(usage>=0x4f&&usage<=0x52);
    int step=(mods&2)||usage==0x50||usage==0x52?-1:1;
    bool activate=!repeat&&(c==10||c==13||c==' ');
    if(g_bar_focus>=0){
        auto l=wm_taskbar_snapshot().layout;
        int n=wm_bar_count(l),i=g_bar_focus<n?g_bar_focus:0;
        if(move)wm_bar_select((i+n+step)%n);
        else if(c==27)wm_bar_select(-1);
        else if(activate){
            wm_bar_select(-1);
            auto r=wm_bar_target(l,i);
            if(!i)wm_menu_open();
            else if(i==1)wm_task_view_open();
            else wm_taskbar_click_bar(r.x+r.w/2);
        }
        return true;
    }
    if(g_taskbar_popup!=1&&g_taskbar_popup!=2&&g_taskbar_popup!=5&&g_taskbar_popup!=4)return false;
    if(c==27||g_taskbar_popup==4){if(c==27||activate)wm_taskbar_close();return true;}
    bool wifi=g_taskbar_popup==5;
    if(wifi&&wm_picker.submit)return true;
    if(wifi&&wm_picker.selected>=0){
        wm_picker.form_key(g_quick_selected,(unsigned char)c,step<0,repeat,g_tick_count);
        wm_taskbar_damage();return true;
    }
    auto panel=wm_taskbar_panel(wm_taskbar_snapshot());
    int n=wifi?(int)wm_picker.count+2+wm_wifi_status.available:panel.count;
    if(n<=0){wm_taskbar_close();return true;}
    if(g_quick_selected>=n)g_quick_selected=0;
    if(move){
        int i=g_quick_selected=wifi?wm_picker.next_row(g_quick_selected,step,wm_wifi_status.available):(g_quick_selected+n+step)%n;
        if(wifi&&i<(int)wm_picker.count){
            if(i<(int)wm_picker.first)wm_picker.first=i;
            if(i>=(int)(wm_picker.first+wm_picker.rows()))wm_picker.first=i+1-wm_picker.rows();
        }else if(!wifi)g_taskbar_first=flyout_max(0,flyout_min(i,panel.count-panel.rows));
        wm_taskbar_damage(false);
    }else if(activate){
        int i=g_quick_selected;
        if(wifi){
            if(i<(int)wm_picker.count&&(i<(int)wm_picker.first||i>=(int)(wm_picker.first+wm_picker.rows()))){
                g_quick_selected=wm_picker.first;wm_taskbar_damage(false);return true;
            }
            auto r=wm_wifi_target(panel,i);
            wm_taskbar_popup_click(r.x+r.w/2,r.y+r.h/2);
            if(wm_picker.selected>=0)g_quick_selected=0;
        }else wm_taskbar_popup_click(panel.x+10,panel.y+40+(i-g_taskbar_first)*32);
    }
    return true;
}
static void wm_taskbar_scroll(int delta) {
    if(g_taskbar_popup==5){
        int first=(int)wm_picker.first+delta,last=wm_picker.count-wm_picker.rows();
        if(wm_picker.selected<0&&last>0){
            wm_picker.first=first<0?0:first>last?last:first;
            g_quick_selected=wm_picker.first;
            wm_taskbar_damage(false);
        }
        return;
    }
    if(g_taskbar_popup==4||g_taskbar_popup==9)return;
    if(g_taskbar_popup==6){if(g_quick_selected==4)wm_quick_volume((int)g_audio_mixer.value.percent-delta*5);return;}
    if(g_taskbar_popup==7||g_taskbar_popup==8){
        int n=wm_switch_count();if(!n)return;
        if(g_taskbar_popup==7)g_alt_tab_index=flyout_max(0,flyout_min(n-1,g_alt_tab_index+delta));
        else {g_view_on_desktops=false;g_view_selected=flyout_max(0,flyout_min(n-1,g_view_selected+delta));}
        wm_taskbar_damage(false);return;
    }
    if(g_taskbar_popup==3){
        TtyIrqGuard guard;
        int next=(int)g_audio_mixer.value.percent-delta*5;
        g_audio_mixer.percent(next<0?0:next>100?100:next);return;
    }
    auto snapshot=wm_taskbar_snapshot();auto panel=wm_taskbar_panel(snapshot);
    g_taskbar_first+=delta;
    int last=panel.count-panel.rows;if(last<0)last=0;
    if(g_taskbar_first>last)g_taskbar_first=last;
    if(g_taskbar_first<0)g_taskbar_first=0;
    wm_taskbar_damage(false);
}
static int wm_taskbar_popup_hover(int x,int y) {
    if(g_taskbar_popup==6)return quick_flyout(fb->width,fb->height,g_taskbar_h,g_font_scale_100,battery::value.detected).hit(x,y);
    if(g_taskbar_popup==7||g_taskbar_popup==8){
        auto l=wm_switch_layout();int desk=l.desktop_hit(x,y);
        if(l.overview)for(int i=-1;i<=1;++i)
            if(l.desktop_control(i).contains(x,y))return 110+i;
        if(desk<0)return l.card_hit(x,y);
        if(wm_desktop_first()+desk>=g_workspace_count)return -1;
        return g_workspace_count>1&&l.desktop_close(desk).contains(x,y)?120+desk:100+desk;
    }
    if(!g_taskbar_popup||g_taskbar_popup>=3)return -1;
    auto panel=wm_taskbar_panel(wm_taskbar_snapshot());
    if(x<panel.x||x>=panel.x+panel.w||y<panel.y+36||y>=panel.y+36+panel.rows*32)return -1;
    return (y-panel.y-36)/32;
}
// Start and shell controls share a one-pixel outline. Sample both radii
// about the same center, blending each pixel once against the panel.
template<class Rect>
static void wm_shell_control(FlyoutRect r,int radius,uint32_t edge,uint32_t fill,
                             int min_y,int max_y,Rect rect){
    if(r.w<=0||r.h<=0)return;
    int rad=flyout_min(radius,flyout_min(r.w/2,r.h/2));
    if(rad<=0){rect(r.x,r.y,r.w,r.h,fill);return;}
    int x2=r.x+r.w,y2=r.y+r.h;
    rect(r.x+rad,r.y,r.w-2*rad,1,edge);
    rect(r.x+rad,y2-1,r.w-2*rad,1,edge);
    rect(r.x,r.y+rad,1,r.h-2*rad,edge);
    rect(x2-1,r.y+rad,1,r.h-2*rad,edge);
    rect(r.x+1,r.y+rad,r.w-2,r.h-2*rad,fill);
    rect(r.x+rad,r.y+1,r.w-2*rad,rad-1,fill);
    rect(r.x+rad,y2-rad,r.w-2*rad,rad-1,fill);
    int outer=rad*rad*64,inner=(rad-1)*(rad-1)*64;
    for(int j=0;j<rad;++j)for(int i=0;i<rad;++i){
        // Mirror the same 4x4 sample grid into all four corners.
        unsigned inside=0,body=0;
        for(int sy=1;sy<8;sy+=2)for(int sx=1;sx<8;sx+=2){
            int dx=8*(rad-i)-sx,dy=8*(rad-j)-sy;
            int d=dx*dx+dy*dy;
            inside+=d<=outer;body+=d<=inner;
        }
        if(!inside)continue;
        for(int c=0;c<4;++c){
            int x=(c&1)?x2-1-i:r.x+i,y=(c&2)?y2-1-j:r.y+j;
            if(x<0||x>=(int)fb->width||x<g_ui_clip_left||x>=g_ui_clip_right||
               y<0||y>=(int)fb->height||y<min_y||y>max_y||y<g_ui_clip_top||y>=g_ui_clip_bottom)continue;
            auto& pixel=((uint32_t*)(g_master_backbuffer+(uint64_t)y*fb->pitch))[x];
            uint32_t result=0xff000000;
            for(int shift=0;shift<24;shift+=8){
                unsigned sum=((pixel>>shift)&255)*(16-inside)
                    +((edge>>shift)&255)*(inside-body)+((fill>>shift)&255)*body;
                result|=((sum+8)>>4)<<shift;
            }
            pixel=result;
        }
    }
}
static void wm_taskbar_paint_popup(const TaskbarPopup& panel,int min_y,int max_y) {
    auto rect=[&](int x,int y,int w,int h,uint32_t color){
        for(int py=y;py<y+h;++py){
            if(py<min_y||py>max_y||py<g_ui_clip_top||py>=g_ui_clip_bottom||py<0||py>=(int)fb->height)continue;
            auto* pixels=(uint32_t*)(g_master_backbuffer+(uint64_t)py*fb->pitch);
            int right=x+w;if(right>(int)fb->width)right=fb->width;
            int left=x<0?0:x;
            if(left<g_ui_clip_left)left=g_ui_clip_left;
            if(right>g_ui_clip_right)right=g_ui_clip_right;
            if(right>left)memset_32(pixels+left,color,right-left);
        }
    };
    rect(panel.x,panel.y,panel.w,panel.h,0xff151b2e);
    if(g_taskbar_popup==5){
        const auto& state=wm_wifi_status;
        auto label=[&](int top,int height,const char* text,uint32_t color,unsigned scale){
            int baseline=panel.y+top+(height-(int)wm_text_height(scale))/2;
            wm_draw_string(panel.x+16,baseline,text,color,scale,panel.w-32);
        };
        char name[33]{};
        for(unsigned i=0;i<state.ssid_length&&i<32;++i){
            unsigned c=state.ssid[i];name[i]=c>=32&&c<=126?(char)c:'?';
        }
        bool off=state.state==NET_WIFI_SESSION_DISABLED;
        const char* status=off?(state.busy?"Stopping Wi-Fi...":"Wi-Fi is off"):state.selected?(wm_wifi_address_ready?(wifi_indoor_only(state.channel)?wifi_link_label(state.channel):state.channel>14?"Connected, secured (5 GHz)":"Connected, secured (2.4 GHz)"):"Requesting address..."):state.sleeping?"Sleeping":
            !state.available?"Adapter unavailable":!state.busy?"Disconnected":
            state.state==NET_WIFI_SESSION_RECONNECTING?"Reconnecting...":
            state.state==NET_WIFI_SESSION_RUNNING?"Connecting...":
            state.state==NET_WIFI_SESSION_NETWORKING?"Requesting address...":"Finding networks...";
        rect(panel.x,panel.y,panel.w,38,0xff303955);
        wm_draw_string(panel.x+16,panel.y+(38-(int)wm_text_height(g_font_scale_100))/2,
                       name[0]?name:"Wi-Fi",0xffeeeeff,g_font_scale_100,panel.w-108);
        if(state.available){
            int sx=panel.x+panel.w-50;
            wm_draw_string(sx-30,panel.y+(38-(int)wm_text_height(wm_clock_scale()))/2,
                           off?"Off":"On",0xffeeeeff,wm_clock_scale(),28);
            rect(sx,panel.y+10,36,18,off?0xff626881:0xff5b81d7);
            rect(sx+(off?3:21),panel.y+13,12,12,0xffffffff);
        }
        label(38,36,wm_picker.note?wm_picker.note:status,0xffbfc9e8,wm_clock_scale());
        for(unsigned row=0;row<wm_picker.rows();++row){
            unsigned i=wm_picker.first+row;
            auto& group=wm_picker.groups[i];auto& entry=wm_picker.entries[wifi_display_index(&group)];
            bool allowed=wm_picker.selectable(i);
            int y=panel.y+74+32*row,ty=y+(32-(int)wm_text_height(wm_clock_scale()))/2;
            bool current=wm_picker.linked&&i==0;
            if(current){
                rect(panel.x+8,y,panel.w-16,31,0xff29476a);
                rect(panel.x+8,y+4,3,23,0xff80ceff);
            }else if((int)i==wm_picker.selected)rect(panel.x+8,y,panel.w-16,31,0xff485482);
            char title[33]{};
            for(unsigned k=0;k<entry.ssid_length&&k<32;++k){
                unsigned c=entry.ssid[k];title[k]=c>=32&&c<127?(char)c:'?';
            }
            int signal=current?state.signal_dbm:entry.signal_dbm;
            int bars=signal>=-60?3:signal>=-72?2:1;
            for(int b=0;b<3;++b)rect(panel.x+16+5*b,y+20-4*b,3,4+4*b,b<bars?0xffd4dbff:0xff58607c);
            wm_draw_string(panel.x+40,ty,title,allowed?0xffeeeeff:0xff939ab3,wm_clock_scale(),panel.w-147);
            wm_draw_string(panel.x+panel.w-98,ty,current?(wm_wifi_address_ready?"Connected":"Linking..."):allowed?(wifi_indoor_only(entry.channel)?"Indoor only":wifi_band_label(entry.channel)):"Unavailable",current?0xff94efcc:0xffacb7d9,wm_clock_scale(),85);
        }
        int offset=wm_picker.extra();
        if(wm_picker.selected>=0){
            if(wm_picker.policy){
                int cy=panel.y+offset-22;
                bool checked=wm_picker.policy==WIFI_AUTOMATIC;
                rect(panel.x+15,cy,16,16,checked?0xff799aff:0xffaab3cd);
                if(!checked)rect(panel.x+17,cy+2,12,12,0xff303955);
                else for(int i=0;i<10;++i)rect(panel.x+18+i,cy+(i<4?7+i:13-i),2,2,0xffffffff);
                wm_draw_string(panel.x+40,cy+8-(int)wm_text_height(wm_clock_scale())/2,
                    "Connect automatically",0xffeeeeff,wm_clock_scale(),panel.w-52);
            }
            if(wm_picker.using_saved()){
                rect(panel.x+12,panel.y+offset,panel.w-24,31,0xff364366);
                label(offset,31,"Change password",0xffeeeeff,wm_clock_scale());
            }else{
            char mask[64]{};
            for(unsigned i=0;i<wm_picker.length;++i)mask[i]='*';
            rect(panel.x+12,panel.y+offset,panel.w-24,31,0xff303955);
            const char* visible=mask;
            auto scale=wm_clock_scale();
            while(*visible&&wm_text_width(visible,scale)>panel.w-36)++visible;
            label(offset,31,wm_picker.length?visible:" Password",wm_picker.length?0xffeeeeff:0xffaab3cd,scale);
            if(wm_picker.caret_visible&&!wm_picker.expired&&!wm_picker.submit){
                int height=wm_text_height(scale);
                rect(panel.x+16+wm_text_width(visible,scale),panel.y+offset+(31-height)/2,
                     text_caret_width,height,text_caret_color);
            }
            }
            label(offset+36,34,wm_picker.submit?"":"Back",0xffbfc9e8,wm_clock_scale());
            rect(panel.x+panel.w/2,panel.y+offset+36,panel.w/2-12,34,0xff4466a2);
            wm_draw_string(panel.x+panel.w/2+16,panel.y+offset+36+(34-(int)wm_text_height(wm_clock_scale()))/2,
                           wm_picker.submit?"Connecting...":"Connect",0xffeeeeff,wm_clock_scale(),panel.w/2-30);
        }
        rect(panel.x+8,panel.y+offset+78,panel.w-16,28,0xff364366);
        label(offset+110,28,"Network Settings",0xffeeeeff,wm_clock_scale());
        bool scanning=wm_picker.submit||(wm_picker.owner?(!wm_picker.count||wm_picker.refreshing||wm_picker.preview):state.busy);
        label(offset+78,28,state.selected?"Disconnect":scanning?"Cancel":"Find networks",
              state.available&&!off?0xffeeeeff:0xff77819d,wm_clock_scale());
        auto r=wm_wifi_target(panel,g_quick_selected);
        rect(r.x,r.y,r.w,2,0xffdfcaff);rect(r.x,r.y+r.h-2,r.w,2,0xffdfcaff);
        return;
    }
    // Rounded inset controls on an opaque cached flyout. A one-pixel focus
    // ring remains visible with both mouse hover and keyboard navigation.
    auto frame=[&](FlyoutRect r,int rad,uint32_t edge,uint32_t fill){
        wm_shell_control(r,rad,edge,fill,min_y,max_y,rect);
    };
    auto round=[&](FlyoutRect r,int rad,uint32_t color){frame(r,rad,color,color);};
    auto icon_pixel=[&](int x,int y,uint32_t color){
        if(x<0||y<min_y||y>max_y||y<g_ui_clip_top||y>=g_ui_clip_bottom||
           x<g_ui_clip_left||x>=g_ui_clip_right||x>=(int)fb->width||y>=(int)fb->height)return;
        auto* row=(uint32_t*)(g_master_backbuffer+(uint64_t)y*fb->pitch);
        row[x]=color;
    };
    if(g_taskbar_popup==6){
        auto q=quick_flyout(fb->width,fb->height,g_taskbar_h,g_font_scale_100,battery::value.detected);
        auto px=[&](int v){return q.px(v);};
        unsigned label=q.scale,small=flyout_max(40,q.scale*82/100);
        rect(panel.x,panel.y,panel.w,panel.h,0xff1b202f);
        rect(panel.x,panel.y,panel.w,1,0xff52617c);
        wm_draw_string(panel.x+px(16),panel.y+px(13),"Quick settings",0xfff5f5ff,label,panel.w-px(32));
        const bool wifi=wm_wifi_present;
        const bool connected=wm_wifi_address_ready||wm_ethernet_connected;
        const bool sound=!g_audio_mixer.value.muted&&g_audio_mixer.value.percent;
        const char* primary[]={wifi?"Wi-Fi":"Network","Sound","Power","Settings"};
        const char* secondary[]={connected?"Connected":wifi?"Wi-Fi networks":"Offline",
            g_audio_mixer.value.muted?"Muted":sound?"On":"Silent",nullptr,nullptr};
        for(int i=0;i<4;++i){
            auto r=q.tile(i);bool hover=r.contains(g_mouse_x,g_mouse_y);
            bool active=i==0?connected:i==1?sound:false;
            bool focus=g_quick_selected==i;
            uint32_t edge=focus?0xffc7b6ff:hover?0xff7184ad:0xff404b65;
            uint32_t fill=active?(hover?0xff465d92:0xff344970):hover?0xff323b51:0xff272f43;
            frame(r,px(8),focus||hover?edge:fill,fill);
            int ix=r.x+px(9),iy=r.y+px(17),size=px(26);
            if(i==0)wm_draw_network_icon(ix,iy,size,wm_ethernet_connected&&!wifi,min_y,max_y);
            else if(i==1)wm_draw_volume_icon(ix,iy,size,g_audio_mixer.value.percent,g_audio_mixer.value.muted,min_y,max_y);
            else for(int dy=0;dy<size;++dy)for(int dx=0;dx<size;++dx){
                unsigned n=i==2?power_icon_coverage(true,dx,dy,size):settings_icon_coverage(dx,dy,size);
                if(n)icon_pixel(ix+dx,iy+dy,ui_font_blend(fill,0xfff0f1ff,(uint8_t)(n*255/16)));
            }
            int text_x=r.x+px(43);
            wm_draw_string(text_x,r.y+(secondary[i]?px(9):(r.h-(int)wm_text_height(label))/2),primary[i],0xfff2f3ff,label,r.w-px(49));
            if(secondary[i])wm_draw_string(text_x,r.y+px(32),secondary[i],0xffb7c4e2,small,r.w-px(49));
        }
        wm_draw_string(panel.x+px(16),panel.y+px(186),"Volume",0xffe5e7f4,label,panel.w-px(32));
        auto slider=q.slider();int cy=q.center(),left=q.rail_left(),right=q.rail_right();
        bool mute=g_audio_mixer.value.muted;unsigned level=g_audio_mixer.value.percent;
        if(g_quick_selected==4)frame(slider,px(7),0xffc7b6ff,0xff202838);
        wm_draw_volume_icon(slider.x+px(7),cy-px(11),px(22),level,mute,min_y,max_y);
        int thumb=left+(right-left)*(int)level/100;
        round({left,cy-px(3),right-left,px(6)},px(3),0xff47546e);
        if(thumb>left)round({left,cy-px(3),thumb-left,px(6)},px(3),mute?0xff7f88a4:0xffad9bff);
        round({thumb-px(7),cy-px(7),px(14),px(14)},px(7),0xffeee8ff);
        char value[16];to_str(level,value);resources::append(value,sizeof(value),"%");
        wm_draw_string(right+px(10),cy-(int)wm_text_height(small)/2,value,0xffe5e7f4,small,px(35));
        if(!battery::value.detected)return;
        rect(panel.x,panel.y+px(260),panel.w,1,0xff333c50);
        auto batt=q.battery();char battery_label[64]{};
        if(battery::value.detected){
            resources::copy(battery_label,sizeof(battery_label),"Battery");
            if(battery::value.percent>=0){
                char number[16];to_str(battery::value.percent,number);
                resources::append(battery_label,sizeof(battery_label),"  ");
                resources::append(battery_label,sizeof(battery_label),number);
                resources::append(battery_label,sizeof(battery_label),"%");
            }
            resources::append(battery_label,sizeof(battery_label),battery::value.ac_known&&battery::value.ac?"  -  AC connected":"  -  Details");
            frame(batt,px(6),g_quick_selected==5?0xffc7b6ff:batt.contains(g_mouse_x,g_mouse_y)?0xff7184ad:0xff404b65,0xff272f43);
        }
        wm_draw_string(batt.x+px(8),batt.y+(batt.h-(int)wm_text_height(small))/2,battery_label,0xffb6c2da,small,batt.w-px(16));
        return;
    }
    if(g_taskbar_popup==9){
        auto px=[&](int v){return wm_quick_scale(v);};
        rect(panel.x,panel.y,panel.w,panel.h,0xff1b202f);
        rect(panel.x,panel.y,panel.w,1,0xff52617c);
        wm_draw_string(panel.x+px(16),panel.y+px(13),"Notifications",0xfff5f5ff,g_font_scale_100,panel.w-px(32));
        wm_draw_string(panel.x+px(16),panel.y+px(34),"System activity this session",0xffaeb8d0,wm_clock_scale(),panel.w-px(32));
        for(int i=0;i<3;++i){
            const char* text=g_quick_notices[i];
            if(!text&&i==0)text="No recent notifications";
            if(!text)continue;
            FlyoutRect r{panel.x+px(12),panel.y+px(58+i*44),panel.w-px(24),px(38)};
            frame(r,px(7),i==g_quick_selected?0xffd5c0ff:0xff39445c,i==g_quick_selected?0xff383c59:0xff252d40);
            wm_draw_string(r.x+px(12),r.y+(r.h-(int)wm_text_height(wm_clock_scale()))/2,text,0xffe5e9f8,wm_clock_scale(),r.w-px(24));
        }
        return;
    }
    if(g_taskbar_popup==7||g_taskbar_popup==8){
        auto l=wm_switch_layout();auto px=[&](int v){return l.px(v);};
        unsigned label=l.scale,small=flyout_max(40,l.scale*82/100);
        // Prefer published frames, otherwise use retained CPU surfaces. Never sample VRAM.
        auto preview_source=[](auto* win,int& sw,int& sh,int& stride)->const uint32_t*{
            const auto& slot=wm_frame_publication(win);
            if(slot.video||g_gpu_quarantine_sources)return nullptr;
            const uint32_t* pixels=win->buffer;
            sw=win->canvas_width;sh=win->canvas_height;stride=win->buffer_pitch/4;
            if(slot.pixels){pixels=slot.pixels;sw=slot.width;sh=slot.height;stride=slot.width;}
            return sw>0&&sh>0&&sw<=3840&&sh<=2160&&stride>=sw&&stride<=4096?pixels:nullptr;
        };
        rect(panel.x,panel.y,panel.w,panel.h,0xff1b202f);rect(panel.x,panel.y,panel.w,1,0xff596987);
        wm_draw_string(panel.x+l.padding,panel.y+px(12),l.overview?"Task view":"Switch windows",0xfff5f5ff,label,panel.w-2*l.padding);
        char subtitle[64]="Desktop ";to_str(g_desktop_workspace+1,subtitle+8);
        char number[16];to_str(wm_switch_count(),number);resources::append(subtitle,sizeof(subtitle),"  |  ");
        resources::append(subtitle,sizeof(subtitle),number);resources::append(subtitle,sizeof(subtitle),wm_switch_count()==1?" window":" windows");
        wm_draw_string(panel.x+l.padding,panel.y+px(33),subtitle,0xffaeb8d0,small,panel.w-2*l.padding);
        const int first=wm_switch_first(l),count=wm_switch_count();
        if(!count)wm_draw_string(panel.x+l.padding,panel.y+l.header+px(40),"No open windows on this desktop",0xffbac5de,label,panel.w-2*l.padding);
        for(int i=0;i<l.capacity&&first+i<count;++i){
            auto r=l.card(i);auto* win=wm_find_window(wm_switch_id(first+i));
            if(!wm_workspace_member(win))continue;
            bool selected=first+i==wm_switch_selected()&&!(l.overview&&g_view_on_desktops);
            bool hover=r.contains(g_mouse_x,g_mouse_y);
            frame(r,px(8),selected?0xffc6b1ff:hover?0xff7f91b7:0xff414d67,selected?0xff353c57:0xff252c3d);
            const Image& icon=wm_window_icons(win).popup;
            int icon_size=px(20),icon_x=r.x+px(8),icon_y=r.y+px(7);
            if(icon.pixels)wm_draw_icon(icon,icon_x+(icon_size-(int)icon.width)/2,icon_y+(icon_size-(int)icon.height)/2,
                icon_x>g_ui_clip_left?icon_x:g_ui_clip_left,
                icon_y>min_y?icon_y:min_y,flyout_min(icon_x+icon_size,g_ui_clip_right),
                flyout_min(icon_y+icon_size,max_y+1));
            wm_draw_string(r.x+px(35),r.y+px(9),win->title,0xffeef0ff,small,r.w-px(45));
            FlyoutRect preview{r.x+px(9),r.y+px(33),r.w-px(18),r.h-px(43)};
            round(preview,px(4),0xff141922);
            int sw=0,sh=0,stride=0;
            if(const auto* pixels=preview_source(win,sw,sh,stride)){
                int dw=preview.w-px(4),dh=preview.h-px(4);
                if((int64_t)dw*sh>(int64_t)dh*sw)dw=dh*sw/sh;else dh=dw*sh/sw;
                int ox=preview.x+(preview.w-dw)/2,oy=preview.y+(preview.h-dh)/2;
                for(int y=0;y<dh;++y){
                    if(oy+y<min_y||oy+y>max_y||oy+y<g_ui_clip_top||oy+y>=g_ui_clip_bottom)continue;
                    const uint32_t* source=pixels+(uint64_t)(y*sh/dh)*stride;
                    for(int x=0;x<dw;++x)icon_pixel(ox+x,oy+y,source[x*sw/dw]|0xff000000);
                }
            }else wm_draw_string(preview.x+px(8),preview.y+preview.h/2-(int)wm_text_height(small)/2,
                "Preview unavailable",0xff8291ad,small,preview.w-px(16));
            if(win->minimized){
                FlyoutRect tag{preview.x+px(5),preview.y+px(5),px(75),px(18)};
                round(tag,px(4),0xff303953);
                wm_draw_string(tag.x+px(5),tag.y+px(1),"Minimized",0xffc2cbe2,small,tag.w-px(10));
            }
        }
        if(l.overview){
            int y=panel.y+panel.h-l.footer;
            int base=wm_desktop_first();
            wm_draw_string(panel.x+l.padding,y+px(8),"Desktops",0xffe5e7f4,label,panel.w-2*l.padding-px(206));
            for(int dir=-1;dir<=1;++dir){
                if(dir&&g_workspace_count<=4)continue;
                auto b=l.desktop_control(dir);
                bool enabled=dir==0?g_workspace_count<WM_DESKTOP_LIMIT:dir<0?base>0:base+4<(int)g_workspace_count;
                bool hot=enabled&&b.contains(g_mouse_x,g_mouse_y);
                uint32_t ink=enabled?0xffeff0ff:0xff8591ab,fill=hot?0xff404e70:0xff29344b;
                frame(b,px(6),hot?0xff889ac0:0xff465475,fill);
                if(!dir){
                    int cx=b.x+px(16),cy=b.y+b.h/2;
                    rect(cx-px(5),cy,px(10)+1,1,ink);
                    rect(cx,cy-px(5),1,px(10)+1,ink);
                    wm_draw_string(b.x+px(30),b.y+(b.h-(int)wm_text_height(small))/2,
                                   enabled?"New desktop":"Limit reached",ink,small,b.w-px(34));
                }else{
                    int size=px(18);
                    for(int j=0;j<size;++j)for(int i=0;i<size;++i){
                        unsigned a=start_menu_chevron_coverage(dir>0,i,j,size);
                        if(a)icon_pixel(b.x+(b.w-size)/2+i,b.y+(b.h-size)/2+j,ui_font_blend(fill,ink,a*255/16));
                    }
                }
            }
            for(int slot=0;slot<4&&base+slot<(int)g_workspace_count;++slot){
                int i=base+slot;
                auto r=l.desktop(slot);bool current=(unsigned)i==g_desktop_workspace;
                bool focused=g_view_on_desktops&&(unsigned)i==g_view_desktop;
                bool hover=r.contains(g_mouse_x,g_mouse_y);
                frame(r,px(7),focused?0xffc7b6ff:current?0xff7e90d1:hover?0xff61739b:0xff414d67,current?0xff34466c:0xff252d40);
                char name[32]="Desktop ";to_str(i+1,name+8);
                int text_w=r.w-px(g_workspace_count>1?38:16);
                wm_draw_string(r.x+px(8),r.y+px(8),name,0xffeef1ff,
                               (int)wm_text_width(name,label)>text_w?small:label,text_w);
                if(g_workspace_count>1){
                    auto close=l.desktop_close(slot);
                    bool hot=close.contains(g_mouse_x,g_mouse_y);
                    uint32_t bg=hot?0xff90394e:current?0xff34466c:0xff252d40;
                    if(hot)round(close,px(5),bg);
                    int size=px(18);
                    for(int dy=0;dy<size;++dy)for(int dx=0;dx<size;++dx){
                        unsigned a=0;
                        for(int v=1;v<8;v+=2)for(int u=1;u<8;u+=2){
                            int xx=(dx*8+u)*24/size-96,yy=(dy*8+v)*24/size-96;
                            if(power_icon_stroke(xx,yy,-50,-50,50,50)||power_icon_stroke(xx,yy,-50,50,50,-50))++a;
                        }
                        if(a)icon_pixel(close.x+(close.w-size)/2+dx,close.y+(close.h-size)/2+dy,
                                        ui_font_blend(bg,hot?0xffffffff:0xffced6ec,a*255/16));
                    }
                }
                // Draw a small desktop in stacking order from retained compositor frames.
                int screen_w=fb->width,screen_h=fb->height;
                int dw=r.w-px(16),dh=r.h-px(60);
                if(dw*screen_h>dh*screen_w)dw=dh*screen_w/screen_h;
                else dh=dw*screen_h/screen_w;
                int ox=r.x+(r.w-dw)/2,oy=r.y+px(31)+(r.h-px(60)-dh)/2;
                for(int y=0;y<dh;++y){
                    if(oy+y<min_y||oy+y>max_y||oy+y<g_ui_clip_top||oy+y>=g_ui_clip_bottom)continue;
                    for(int x=0;x<dw;++x){
                        int sx=x*screen_w/dw,sy=y*screen_h/dh;
                        icon_pixel(ox+x,oy+y,g_wallpaper?g_wallpaper[sy*screen_w+sx]|0xff000000:0xff182336);
                    }
                }
                int n=0;
                for(int w=0;w<g_window_count;++w){
                    auto* win=g_window_list[w];
                    if(!win||!win->visible||win->snip_overlay||win->workspace!=(unsigned)i)continue;
                    ++n;
                    if(win->minimized||win->w<=0||win->h<=0)continue;
                    int left=(int64_t)win->x*dw/screen_w,top=(int64_t)win->y*dh/screen_h;
                    int ww=flyout_max(1,(int64_t)win->w*dw/screen_w),wh=flyout_max(1,(int64_t)win->h*dh/screen_h);
                    int sw=0,sh=0,stride=0;
                    const auto* src=preview_source(win,sw,sh,stride);
                    for(int y=flyout_max(0,top-px(3));y<flyout_min(dh,top+wh);++y){
                        if(oy+y<min_y||oy+y>max_y||oy+y<g_ui_clip_top||oy+y>=g_ui_clip_bottom)continue;
                        for(int x=flyout_max(0,left);x<flyout_min(dw,left+ww);++x){
                            uint32_t color=y<top?0xff8493b3:0xff30394d;
                            if(src&&y>=top)color=src[((int64_t)(y-top)*sh/wh)*stride+(int64_t)(x-left)*sw/ww]|0xff000000;
                            icon_pixel(ox+x,oy+y,color);
                        }
                    }
                }
                char status[32];to_str(n,status);resources::append(status,sizeof(status),n==1?" window":" windows");
                if(current&&r.w>=px(152))resources::append(status,sizeof(status),"  -  Current");
                wm_draw_string(r.x+px(8),r.y+r.h-px(22),status,0xffb7c4e2,small,r.w-px(16));
            }
        }else{
            wm_draw_string(panel.x+l.padding,panel.y+panel.h-px(22),"Tab / Shift+Tab to browse  -  Release Alt to switch",0xffaeb8d0,small,panel.w-2*l.padding);
        }
        if(count>l.capacity){
            char page[48]="Page ";char a[12],b[12];
            to_str(first/l.capacity+1,a);to_str((count+l.capacity-1)/l.capacity,b);
            resources::append(page,sizeof(page),a);resources::append(page,sizeof(page)," / ");resources::append(page,sizeof(page),b);
            wm_draw_string(panel.x+panel.w-px(95),panel.y+px(14),page,0xffb7c4e2,small,px(88));
        }
        return;
    }
    if(g_taskbar_popup==4){
        const auto& s=battery::value;
        rect(panel.x,panel.y,panel.w,32,0xff303955);
        const char* title=battery::warning==2?"Critical battery":battery::warning?"Low battery":"Battery";
        wm_draw_string(panel.x+14,panel.y+8,title,0xffeeeeff,g_font_scale_100,panel.w-28);
        char label[80];
        if(s.percent>=0){to_str(s.percent,label);resources::append(label,sizeof(label),"% remaining");}
        else resources::copy(label,sizeof(label),s.present?"Charge unavailable":"Battery absent or unavailable");
        wm_draw_string(panel.x+16,panel.y+43,label,0xffeeeeff,g_font_scale_100,panel.w-32);
        const char* state=battery::status_text(s);
        resources::copy(label,sizeof(label),state);
        resources::append(label,sizeof(label),!s.ac_known?" | AC unknown":s.ac?" | AC connected":" | AC disconnected");
        wm_draw_string(panel.x+16,panel.y+68,label,0xffbfc9e8,g_font_scale_100,panel.w-32);
        label[0]=0;
        if(battery::warning)resources::copy(label,sizeof(label),"Connect your charger.");
        else if(s.ac_known&&s.ac&&s.status_known&&s.discharging)resources::copy(label,sizeof(label),"Battery reports discharge on AC.");
        else if(s.minutes>=0){to_str(s.minutes,label);resources::append(label,sizeof(label)," min estimated remaining");}
        else if(s.present>1){to_str(s.present,label);resources::append(label,sizeof(label)," batteries installed");}
        wm_draw_string(panel.x+16,panel.y+93,label,0xffbfc9e8,g_font_scale_100,panel.w-32);
        return;
    }
    if(g_taskbar_popup==3){
        AudioVolume state=g_audio_mixer.value;
        VolumePopupLayout volume{panel.x,panel.y,panel.w,panel.h};
        rect(panel.x,panel.y,panel.w,32,0xff303955);
        wm_draw_string(panel.x+14,panel.y+8,"Volume",0xffeeeeff,g_font_scale_100,panel.w-28);
        char label[24];to_str(state.percent,label);resources::append(label,sizeof(label),state.muted?"%  Muted":"%");
        wm_draw_string(panel.x+16,panel.y+44,label,0xffbfc9e8,g_font_scale_100,panel.w-32);
        int cy=volume.slider_y(),left=volume.slider_left(),right=volume.slider_right(),thumb=volume.thumb(state.percent);
        wm_draw_volume_icon(panel.x+19,cy-11,22,state.percent,state.muted,min_y,max_y);
        rect(left,cy-2,right-left,4,0xff465475);
        if(thumb>left)rect(left,cy-2,thumb-left,4,state.muted?0xff8290ac:0xff9d8aff);
        rect(thumb-5,cy-10,10,20,state.muted?0xff9da8c0:0xffd2caff);
        return;
    }
    rect(panel.x,panel.y,panel.w,32,0xff303955);
    wm_draw_string(panel.x+10,panel.y+8,g_taskbar_popup==1?"More apps":"Open windows",0xffeeeeff,g_font_scale_100,panel.w-20);
    for(int row=0;row<panel.rows;++row){
        Window* win=wm_find_window(panel.ids[g_taskbar_first+row]);if(!win)continue;
        int y=panel.y+36+row*32;
        bool hover=g_mouse_x>=panel.x&&g_mouse_x<panel.x+panel.w&&g_mouse_y>=y&&g_mouse_y<y+32;
        if(g_taskbar_first+row==g_quick_selected||hover)rect(panel.x+2,y,panel.w-4,32,0xff364366);
        const Image& icon=wm_window_icons(win).popup;
        int slot_x=panel.x+8,slot_y=y+4,size=resources::popup_icon_size;
        int top=min_y>g_ui_clip_top?min_y:g_ui_clip_top;
        int bottom=max_y+1<g_ui_clip_bottom?max_y+1:g_ui_clip_bottom;
        if(icon.pixels)wm_draw_icon(icon,slot_x+(size-(int)icon.width)/2,slot_y+(size-(int)icon.height)/2,
            slot_x>g_ui_clip_left?slot_x:g_ui_clip_left,
            slot_y>top?slot_y:top,
            slot_x+size<g_ui_clip_right?slot_x+size:g_ui_clip_right,
            slot_y+size<bottom?slot_y+size:bottom);
        char label[96];resources::copy(label,sizeof(label),win->title);
        if(g_taskbar_popup==2){char number[24];to_str(win->id,number);resources::append(label,sizeof(label)," #");resources::append(label,sizeof(label),number);}
        wm_draw_string(panel.x+40,y+8,label,win->id==g_focused_win_id?0xffffffff:0xffbfc9e8,g_font_scale_100,panel.w-52);
    }
    if(panel.count>panel.rows){
        int track=panel.rows*32;
        int thumb=track*panel.rows/panel.count;
        rect(panel.x+panel.w-4,panel.y+36+track*g_taskbar_first/panel.count,2,thumb,0xff8295c4);
    }
}
// All popup modes use the same cache, clipping and damage contract. New content
// invalidates it through wm_taskbar_damage; animation frames only copy pixels.
static void wm_taskbar_render_popup(int min_y,int max_y) {
    if(!g_taskbar_popup)return;
    auto snapshot=wm_taskbar_snapshot();auto panel=wm_taskbar_panel(snapshot);
    if(!panel.count){wm_taskbar_close();return;}
    wm_last_taskbar_panel={panel.x,panel.y,panel.x+panel.w,panel.y+panel.h};
    int last=panel.count-panel.rows;
    if(g_taskbar_first>last)g_taskbar_first=last;
    uint64_t key=1469598103934665603ULL;
    auto hash=[&](uint64_t value){key=(key^value)*1099511628211ULL;};
    hash(g_taskbar_popup_revision);hash(g_taskbar_popup);hash(g_taskbar_first);
    hash(panel.x);hash(panel.y);hash(panel.w);hash(panel.h);hash(panel.count);
    hash(fb->pitch);hash(fb->height);hash(g_font_scale_100);hash(g_decoration_epoch);
    hash(g_focused_win_id);hash(wm_taskbar_popup_hover(g_mouse_x,g_mouse_y));
    // Include live state as well as explicit damage: titles/focus can change
    // during a client update without a pointer or popup input event.
    hash(g_audio_mixer.value.percent);hash(g_audio_mixer.value.muted);
    hash(battery::revision);hash(g_desktop_workspace);hash(g_quick_selected);
    if(g_taskbar_popup==7||g_taskbar_popup==8){
        hash(wm_switch_count());hash(wm_switch_selected());hash(g_view_on_desktops);hash(g_view_desktop);hash(g_workspace_count);
        for(int i=0;i<wm_switch_count();++i){
            auto* win=wm_find_window(wm_switch_id(i));
            hash(win?win->id:0);
            if(win){hash(win->minimized);hash(win->workspace);for(const char* p=win->title;*p;++p)hash((unsigned char)*p);}
        }
    }
    if(g_taskbar_popup==5||g_taskbar_popup==6){hash(wm_ethernet_connected);auto state=wm_wifi_status;hash(wm_wifi_address_ready);hash(state.busy);hash(state.selected);hash(state.channel);hash(state.state);hash(state.error);hash(state.generation);hash(state.sleeping);hash(state.available);for(unsigned i=0;i<state.ssid_length&&i<32;++i)hash(state.ssid[i]);}
    for(int i=0;i<panel.rows;++i){
        auto* win=wm_find_window(panel.ids[g_taskbar_first+i]);
        hash(win?win->id:0);
        if(win)for(const char* p=win->title;*p;++p)hash((unsigned char)*p);
    }
    wm_render_cached_popup({panel.x,panel.y,panel.x+panel.w,panel.y+panel.h},key,1,min_y,max_y,
        g_taskbar_popup_renders,g_taskbar_popup_reuses,
        [&](int top,int bottom){wm_taskbar_paint_popup(panel,top,bottom);});
}
static bool wm_volume_pointer(bool held){
    if(!g_volume_drag)return false;
    if(!held||(g_taskbar_popup!=3&&g_taskbar_popup!=6)){g_volume_drag=false;return true;}
    if(g_taskbar_popup==6){
        TtyIrqGuard guard;auto q=quick_flyout(fb->width,fb->height,g_taskbar_h,g_font_scale_100,battery::value.detected);
        wm_quick_volume(q.percent(g_mouse_x));return true;
    }
    TtyIrqGuard guard;
    auto panel=wm_taskbar_panel(wm_taskbar_snapshot());
    VolumePopupLayout volume{panel.x,panel.y,panel.w,panel.h};
    g_audio_mixer.percent(volume.percent(g_mouse_x));g_audio_mixer.mute(0);return true;
}
static void wm_wifi_caret_tick(){
    if(g_taskbar_popup!=5||wm_picker.selected<0||wm_picker.expired||wm_picker.submit||wm_picker.using_saved())return;
    bool visible=wm_picker.caret.visible(g_tick_count);
    if(visible==wm_picker.caret_visible)return;
    wm_picker.caret_visible=visible;
    ++g_taskbar_popup_revision;
    auto panel=wm_taskbar_panel(wm_taskbar_snapshot());
    int top=panel.y+wm_picker.extra();
    wm_dirty_add(panel.x+12,panel.x+panel.w-13,top,top+30);
    g_needs_refresh=true;
}
static void wm_wifi_changed(){
    if(!wm_wifi_present||!fb)return;static uint32_t previous=0xffffffff;
    static bool initialized=false,previous_ready=false;
    if(initialized&&previous_ready!=wm_wifi_address_ready)
        wm_quick_notice(wm_wifi_address_ready?"Wi-Fi connected":"Wi-Fi disconnected");
    previous_ready=wm_wifi_address_ready;initialized=true;
    auto state=wm_wifi_status;uint32_t revision=state.state|(state.busy<<8)|(state.selected<<9)|
        (wm_wifi_strength()<<10)|(state.sleeping<<12)|(state.available<<13)|(wm_wifi_address_ready<<14);
    bool connecting=state.available&&!state.sleeping&&state.busy&&
        (state.state==NET_WIFI_SESSION_RUNNING||state.state==NET_WIFI_SESSION_RECONNECTING||
         (state.state==NET_WIFI_SESSION_NETWORKING&&!wm_wifi_address_ready))&&
        state.state!=NET_WIFI_SESSION_DISABLED&&!wm_wifi_address_ready;
    unsigned phase=connecting?1+(g_tick_count/250)%4:0;
    if(phase!=wm_wifi_phase){
        wm_wifi_phase=phase;
        int x=wm_wifi_tray_x();
        wm_dirty_add(x,x+g_taskbar_h-1,fb->height-g_taskbar_h,fb->height-1);
        g_needs_refresh=true;
    }
    revision^=state.channel*257u;
    revision^=state.generation*16777619u;
    for(unsigned i=0;i<state.ssid_length&&i<32;++i)revision=(revision^state.ssid[i])*16777619u;
    if(revision!=previous){previous=revision;int x=wm_wifi_tray_x();wm_dirty_add(x,x+g_taskbar_h-1,fb->height-g_taskbar_h,fb->height-1);g_needs_refresh=true;if(g_taskbar_popup==5||g_taskbar_popup==6)wm_taskbar_damage(false);}
}
static void wm_audio_changed(){
    TtyIrqGuard guard;
    static int previous_icon=-1;
    const auto& volume=g_audio_mixer.value;
    int icon=volume.muted||!volume.percent?0:volume.percent>50?2:1;
    if(icon!=previous_icon&&fb){
        int x=wm_volume_tray_x();
        wm_dirty_add(x,x+g_taskbar_h-1,fb->height-g_taskbar_h,fb->height-1);
        g_needs_refresh=true;
    }
    previous_icon=icon;
    if(g_taskbar_popup==3||g_taskbar_popup==6)wm_taskbar_damage(false);
}
#endif
