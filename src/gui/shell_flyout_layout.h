#ifndef WYZAR_SHELL_FLYOUT_LAYOUT_H
#define WYZAR_SHELL_FLYOUT_LAYOUT_H
// Geometry shared by hit testing, keyboard focus, thumbnails, and painters.
struct FlyoutRect {
    int x,y,w,h;
    bool contains(int px,int py) const { return px>=x&&py>=y&&px<x+w&&py<y+h; }
};
static int flyout_min(int a,int b){return a<b?a:b;}
static int flyout_max(int a,int b){return a>b?a:b;}
static int flyout_scale(int dp,int scale){return (dp*scale+50)/100;}
struct QuickFlyoutLayout {
    FlyoutRect panel;
    int scale;
    int px(int v)const{return flyout_scale(v,scale);}
    FlyoutRect tile(int i)const{
        int pad=px(16),gap=px(10),w=(panel.w-2*pad-gap)/2;
        return {panel.x+pad+(i%2)*(w+gap),panel.y+px(44)+(i/2)*px(70),w,px(60)};
    }
    FlyoutRect slider()const{return {panel.x+px(16),panel.y+px(210),panel.w-px(32),px(42)};}
    int rail_left()const{return slider().x+px(38);}
    int rail_right()const{return slider().x+slider().w-px(48);}
    int center()const{return slider().y+slider().h/2;}
    int percent(int x)const{
        int l=rail_left(),r=rail_right();
        if(x<=l||r<=l)return 0;if(x>=r)return 100;
        return ((x-l)*100+(r-l)/2)/(r-l);
    }
    FlyoutRect battery()const{return {panel.x+px(16),panel.y+px(266),panel.w-px(32),px(35)};}
    int hit(int x,int y)const{
        for(int i=0;i<4;++i)if(tile(i).contains(x,y))return i;
        if(slider().contains(x,y))return 4;
        if(panel.contains(x,y)&&battery().contains(x,y))return 5;
        return -1;
    }
};
static QuickFlyoutLayout quick_flyout(int width,int height,int taskbar,int scale,bool has_battery=true){
    // A compact fallback for a narrow screen: use proportional metrics.
    int height_dp=has_battery?312:264;
    int usable=flyout_max(1,height-taskbar-16);
    scale=flyout_max(50,flyout_min(scale,flyout_min((width-16)*100/360,usable*100/height_dp)));
    int w=flyout_scale(360,scale),h=flyout_scale(height_dp,scale);
    return {{width-w-8,height-taskbar-h-8,w,h},scale};
}
struct TaskViewLayout {
    FlyoutRect panel;
    int scale,columns,rows,capacity,card_w,card_h,padding,gap,header,footer;
    bool overview;
    int px(int v)const{return flyout_scale(v,scale);}
    FlyoutRect card(int n)const{
        return {panel.x+padding+(n%columns)*(card_w+gap),
                panel.y+header+(n/columns)*(card_h+gap),card_w,card_h};
    }
    FlyoutRect desktop_control(int id)const{
        int right=panel.x+panel.w-padding;
        int w=id==0?px(130):px(30);
        return {right-w-(id==0?0:px(id<0?172:137)),panel.y+panel.h-footer+px(3),w,px(30)};
    }
    FlyoutRect desktop(int n)const{
        int w=(panel.w-2*padding-3*gap)/4;
        return {panel.x+padding+n*(w+gap),panel.y+panel.h-footer+px(40),w,footer-px(48)};
    }
    FlyoutRect desktop_close(int slot)const{
        auto r=desktop(slot);
        return {r.x+r.w-px(29),r.y+px(3),px(26),px(26)};
    }
    int card_hit(int x,int y)const{
        for(int i=0;i<capacity;++i)if(card(i).contains(x,y))return i;
        return -1;
    }
    int desktop_hit(int x,int y)const{
        if(overview)for(int i=0;i<4;++i)if(desktop(i).contains(x,y))return i;
        return -1;
    }
};
static TaskViewLayout task_view_layout(int width,int height,int taskbar,int scale,int count,bool overview){
    int usable=flyout_max(1,height-taskbar-24);
    scale=flyout_max(40,flyout_min(scale,flyout_min((width-24)*100/400,usable*100/(overview?438:266))));
    auto px=[&](int v){return flyout_scale(v,scale);};
    int padding=px(18),gap=px(12),header=px(57),footer=px(overview?200:32);
    int available=width-24-2*padding;
    int columns=flyout_max(1,flyout_min(3,(available+gap)/(px(222)+gap)));
    if(!overview&&count>0&&columns>count)columns=count;
    int card_w=flyout_min(px(268),(available-(columns-1)*gap)/columns);
    if(overview&&columns==1)card_w=flyout_min(px(400),available);
    int card_h=px(176);
    int rows=flyout_max(1,flyout_min(2,(usable-header-footer+gap)/(card_h+gap)));
    int needed=flyout_max(1,(count+columns-1)/columns);rows=flyout_min(rows,needed);
    int w=2*padding+columns*card_w+(columns-1)*gap;
    int h=header+footer+rows*card_h+(rows-1)*gap;
    return {{(width-w)/2,(height-taskbar-h)/2,w,h},scale,columns,rows,rows*columns,card_w,card_h,padding,gap,header,footer,overview};
}
#endif
