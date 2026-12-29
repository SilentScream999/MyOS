#ifndef WYZAR_TASKBAR_H
#define WYZAR_TASKBAR_H
#include "taskbar_layout.h"
#include "wifi_picker.h"
static_assert(MAX_WINDOWS==TASKBAR_MAX_WINDOWS);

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
        if(!win||!win->visible)continue;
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
    snapshot.layout=taskbar_layout(entries,snapshot.count,6+g_sb_w+(10*fb->height)/1080,
                                  (int)fb->width-wm_tray_w()-14,g_wbtn_w,(4*fb->height)/1080);
    return snapshot;
}
static int g_taskbar_group_id=0,g_taskbar_first=0,g_taskbar_anchor=0;
// Popup mode is 0=closed, 1=overflow groups, 2=windows in an application, 3=volume, 4=battery.
static int g_taskbar_popup=0;
static bool g_volume_drag=false;
static uint64_t g_taskbar_popup_revision=1;
static uint64_t g_taskbar_popup_renders=0,g_taskbar_popup_reuses=0;
struct TaskbarPopup {
    int ids[MAX_WINDOWS],count,x,y,w,h,rows;
};
static TaskbarPopup wm_taskbar_panel(const TaskbarSnapshot& snapshot) {
    TaskbarPopup panel{};
    if(g_taskbar_popup>=3){
        auto volume=volume_popup_layout(fb->width,fb->height,g_taskbar_h,g_taskbar_anchor);
        panel.x=volume.x;panel.y=volume.y;panel.w=volume.w;panel.h=volume.h;
        if(g_taskbar_popup==5){int add=24+wm_picker.extra();panel.y-=add;panel.h+=add;}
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
static void wm_taskbar_close() {
    if(!g_taskbar_popup)return;
    if(g_taskbar_popup==5)wm_picker.dismiss(g_tick_count);
    g_taskbar_popup=0;g_taskbar_first=0;g_volume_drag=false;wm_taskbar_damage();
}
static bool wm_wifi_key(char c,uint32_t mods){
    if(g_taskbar_popup!=5||wm_picker.selected<0)return false;
    if(c==27){wm_taskbar_close();return true;}
    if(!(mods&(WIN_MOD_CTRL|WIN_MOD_GUI|WIN_MOD_ALT))){
        wm_picker.input((unsigned char)c,g_tick_count);wm_taskbar_damage(false);
    }
    return true;
}
static bool wm_taskbar_escape(char c,uint32_t mods) {
    if(c!=27||mods||!g_taskbar_popup)return false;
    wm_taskbar_close();return true;
}
static void wm_taskbar_open(int mode,int id,int x) {
    if(g_taskbar_popup==5)wm_picker.dismiss(g_tick_count);
    wm_menu_close();wm_clipboard_close();
    g_taskbar_popup=mode;g_taskbar_group_id=id;g_taskbar_anchor=x;g_taskbar_first=0;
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
static void wm_taskbar_activate(int id) {
    for(int i=0;i<g_window_count;++i)if(g_window_list[i]->id==id){wm_raise_window(i);return;}
}
static void wm_taskbar_click_bar(int x) {
    TtyIrqGuard guard;
    if(wm_ethernet_connected&&x>=wm_ethernet_tray_x()&&x<wm_ethernet_tray_x()+(int)g_taskbar_h){
        wm_taskbar_close();
        if(wm_open_ethernet_settings)wm_open_ethernet_settings();
        return;
    }
    if(wm_wifi_present&&x>=wm_wifi_tray_x()&&x<wm_wifi_tray_x()+(int)g_taskbar_h){
        if(g_taskbar_popup==5)wm_taskbar_close();else wm_taskbar_open(5,0,wm_wifi_tray_x());return;
    }
    if(battery::value.detected&&x>=wm_battery_tray_x()&&x<wm_battery_tray_x()+(int)g_taskbar_h){
        if(g_taskbar_popup==4)wm_taskbar_close();else wm_taskbar_open(4,0,wm_battery_tray_x());
        return;
    }
    if(x>=wm_volume_tray_x()&&x<wm_volume_tray_x()+(int)g_taskbar_h){
        if(g_taskbar_popup==3)wm_taskbar_close();else wm_taskbar_open(3,0,wm_volume_tray_x());
        return;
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
    if(x<panel.x||x>=panel.x+panel.w||y<panel.y||y>=panel.y+panel.h){wm_taskbar_close();return false;}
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
static void wm_taskbar_scroll(int delta) {
    if(g_taskbar_popup==5){
        int first=(int)wm_picker.first+delta,last=wm_picker.count-wm_picker.rows();
        if(wm_picker.selected<0&&last>0){
            wm_picker.first=first<0?0:first>last?last:first;
            wm_taskbar_damage(false);
        }
        return;
    }
    if(g_taskbar_popup==4)return;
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
    if(!g_taskbar_popup||g_taskbar_popup>=3)return -1;
    auto panel=wm_taskbar_panel(wm_taskbar_snapshot());
    if(x<panel.x||x>=panel.x+panel.w||y<panel.y+36||y>=panel.y+36+panel.rows*32)return -1;
    return (y-panel.y-36)/32;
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
        if(hover)rect(panel.x+2,y,panel.w-4,32,0xff364366);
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
    hash(battery::revision);
    if(g_taskbar_popup==5){auto state=wm_wifi_status;hash(wm_wifi_address_ready);hash(state.busy);hash(state.selected);hash(state.channel);hash(state.state);hash(state.error);hash(state.generation);hash(state.sleeping);hash(state.available);for(unsigned i=0;i<state.ssid_length&&i<32;++i)hash(state.ssid[i]);}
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
    if(!held||g_taskbar_popup!=3){g_volume_drag=false;return true;}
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
    if(revision!=previous){previous=revision;int x=wm_wifi_tray_x();wm_dirty_add(x,x+g_taskbar_h-1,fb->height-g_taskbar_h,fb->height-1);g_needs_refresh=true;if(g_taskbar_popup==5)wm_taskbar_damage(false);}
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
    if(g_taskbar_popup==3)wm_taskbar_damage(false);
}
#endif
