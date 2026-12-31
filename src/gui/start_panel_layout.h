#ifndef WYZAR_START_PANEL_LAYOUT_H
#define WYZAR_START_PANEL_LAYOUT_H
#include "shell_flyout_layout.h"

// One stable home/search/all-apps panel. Search remains at the top when
// switching views, and the footer/power hit targets never move mid-query.
struct StartPanelLayout {
    FlyoutRect panel;
    int scale, columns, grid_rows, list_rows;
    int px(int n)const{return flyout_scale(n,scale);}
    FlyoutRect search()const{return {panel.x+px(18),panel.y+px(16),panel.w-px(36),px(42)};}
    FlyoutRect switch_view()const{return {panel.x+panel.w-px(126),panel.y+px(71),px(108),px(28)};}
    FlyoutRect page(int direction)const{
        return {panel.x+panel.w-px(direction<0?194:162),panel.y+px(71),px(28),px(28)};
    }
    FlyoutRect grid(int item)const{
        int pad=px(18),gap=px(7),w=(panel.w-2*pad-(columns-1)*gap)/columns;
        return {panel.x+pad+item%columns*(w+gap),panel.y+px(106)+item/columns*px(76),w,px(70)};
    }
    FlyoutRect list(int row)const{
        return {panel.x+px(18),panel.y+px(106)+row*px(44),panel.w-px(36),px(42)};
    }
    int recent_top()const{return panel.y+px(106)+grid_rows*px(76)+px(12);}
    FlyoutRect recent(int i)const{
        int pad=px(18),gap=px(8),w=(panel.w-2*pad-gap)/2;
        return {panel.x+pad+i*(w+gap),recent_top()+px(25),w,px(48)};
    }
    int footer_top()const{return panel.y+panel.h-px(59);}
    FlyoutRect settings()const{return {panel.x+px(18),footer_top()+px(10),px(126),px(39)};}
    FlyoutRect power()const{return {panel.x+panel.w-px(119),footer_top()+px(10),px(101),px(39)};}
    int grid_capacity()const{return columns*grid_rows;}
};
static StartPanelLayout start_panel_layout(int width,int height,int taskbar,int scale){
    int usable=flyout_max(1,height-taskbar-16);
    scale=flyout_max(48,flyout_min(scale,flyout_min((width-16)*100/560,usable*100/486)));
    auto px=[&](int n){return flyout_scale(n,scale);};
    int w=px(560),h=px(486);
    // At normal and small resolutions the consistent four-column grid
    // has enough width for app labels. 12 entries/page, no loss of pins.
    int cols=4,rows=3;
    int list_rows=flyout_max(1,(h-px(106)-px(59)-px(12))/px(44));
    return {{8,height-taskbar-h-8,w,h},scale,cols,rows,list_rows};
}
#endif
