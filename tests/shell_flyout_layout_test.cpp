#include <cassert>
#include <initializer_list>
#include "../src/gui/shell_flyout_layout.h"
int main(){
    struct Size{int w,h,bar,scale;};
    for(Size s: {Size{640,480,36,100},Size{800,600,40,100},Size{1280,800,44,100},Size{1920,1080,60,100},Size{2560,1440,80,150},Size{3840,2160,120,200}}){
        auto q=quick_flyout(s.w,s.h,s.bar,s.scale);
        assert(q.panel.x>=0&&q.panel.y>=0&&q.panel.x+q.panel.w<=s.w&&q.panel.y+q.panel.h<=s.h-s.bar);
        for(int i=0;i<4;++i){auto r=q.tile(i);assert(q.hit(r.x+r.w/2,r.y+r.h/2)==i);assert(q.panel.contains(r.x,r.y)&&q.panel.contains(r.x+r.w-1,r.y+r.h-1));}
        auto compact=quick_flyout(s.w,s.h,s.bar,s.scale,false);
        assert(compact.panel.h<q.panel.h);
        assert(compact.hit(compact.battery().x,compact.battery().y)==-1);
        for(auto layout:{q,compact}){
            auto low=layout.tile(2);
            assert(layout.slider().y-low.y-low.h>=layout.px(34));
            assert(layout.slider().y+layout.slider().h<=layout.panel.y+layout.panel.h);
            assert(layout.hit(layout.rail_left(),layout.center())==4);
        }
        auto slider=q.slider();assert(q.hit((q.rail_left()+q.rail_right())/2,q.center())==4);
        assert(q.percent(q.rail_left()-5)==0&&q.percent(q.rail_right()+5)==100);
        assert(q.percent((q.rail_left()+q.rail_right())/2)>=49&&q.percent((q.rail_left()+q.rail_right())/2)<=51);
        assert(q.panel.contains(q.battery().x,q.battery().y)&&q.panel.contains(q.battery().x+q.battery().w-1,q.battery().y+q.battery().h-1));
        for(int n=0;n<=32;++n)for(bool overview:{false,true}){
            auto l=task_view_layout(s.w,s.h,s.bar,s.scale,n,overview);
            assert(l.panel.x>=0&&l.panel.y>=0&&l.panel.x+l.panel.w<=s.w&&l.panel.y+l.panel.h<=s.h-s.bar);
            assert(l.capacity==l.columns*l.rows&&l.capacity>0&&l.capacity<=6);
            for(int i=0;i<l.capacity;++i){
                auto r=l.card(i);assert(l.panel.contains(r.x,r.y)&&l.panel.contains(r.x+r.w-1,r.y+r.h-1));
                assert(l.card_hit(r.x+r.w/2,r.y+r.h/2)==i);
            }
            if(overview)for(int i=-1;i<=1;++i){
                auto b=l.desktop_control(i);
                assert(b.y>=l.panel.y+l.panel.h-l.footer&&b.y+b.h<=l.desktop(0).y);
                assert(b.x>=l.panel.x&&b.x+b.w<=l.panel.x+l.panel.w);
                assert(l.card_hit(b.x,b.y)==-1&&l.desktop_hit(b.x,b.y)==-1);
            }
            if(overview)for(int i=0;i<4;++i){
                auto r=l.desktop(i);assert(l.panel.contains(r.x,r.y)&&l.panel.contains(r.x+r.w-1,r.y+r.h-1));
                assert(l.desktop_hit(r.x+r.w/2,r.y+r.h/2)==i);
                auto close=l.desktop_close(i);
                assert(r.contains(close.x,close.y)&&r.contains(close.x+close.w-1,close.y+close.h-1));
                assert(l.desktop_hit(close.x+close.w/2,close.y+close.h/2)==i);
            }
        }
    }
}
