#include <cassert>
#include <initializer_list>
#include "../src/gui/start_panel_layout.h"
int main(){
    struct Size{int w,h,bar,scale;};
    for(Size s:{Size{640,480,36,100},Size{800,600,40,100},Size{1280,800,44,100},Size{1920,1080,60,100},Size{2560,1440,80,150},Size{3840,2160,120,200}}){
        auto l=start_panel_layout(s.w,s.h,s.bar,s.scale);
        auto contains=[&](FlyoutRect r){return l.panel.contains(r.x,r.y)&&l.panel.contains(r.x+r.w-1,r.y+r.h-1);};
        assert(l.panel.x>=0&&l.panel.y>=0&&l.panel.x+l.panel.w<=s.w&&l.panel.y+l.panel.h<=s.h-s.bar);
        assert(contains(l.search())&&contains(l.switch_view())&&contains(l.page(-1))&&contains(l.page(1)));
        assert(l.grid_capacity()==12&&l.list_rows>0);
        for(int i=0;i<l.grid_capacity();++i){auto r=l.grid(i);assert(contains(r));assert(r.y+r.h<l.recent_top());}
        for(int i=0;i<l.list_rows;++i){auto r=l.list(i);assert(contains(r));assert(r.y+r.h<=l.footer_top());}
        for(int i=0;i<2;++i){auto r=l.recent(i);assert(contains(r));assert(r.y+r.h<=l.footer_top());}
        assert(contains(l.settings())&&contains(l.power()));
        assert(l.search().y+l.search().h<l.switch_view().y);
    }
}
