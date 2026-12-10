#ifndef WYZAR_SELECTION_OUTLINE_H
#define WYZAR_SELECTION_OUTLINE_H
#include <stdint.h>
// One immutable rectangle and the instruction panel it must not cover.
struct SelectionOutline {
    int32_t x=0,y=0,w=0,h=0,hint_x=0,hint_y=0,hint_w=0,hint_h=0;
    bool active()const{return w>0&&h>0;}
    bool valid(int width,int height)const{
        auto fits=[&](int x,int y,int w,int h){return x>=0&&y>=0&&w>=0&&h>=0&&
            x<=width&&y<=height&&w<=width-x&&h<=height-y;};
        return fits(x,y,w,h)&&fits(hint_x,hint_y,hint_w,hint_h);
    }
};
static bool selection_outline_equal(const SelectionOutline& a,const SelectionOutline& b){
    if(!a.active()&&!b.active())return true;
    return a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h&&a.hint_x==b.hint_x&&
        a.hint_y==b.hint_y&&a.hint_w==b.hint_w&&a.hint_h==b.hint_h;
}
template<class Span> static void selection_outline_spans(const SelectionOutline& r,int y,Span span){
    if(!r.active()||y<r.y||y>=r.y+r.h)return;
    auto clipped=[&](int left,int right){
        if(y<r.hint_y||y>=r.hint_y+r.hint_h||r.hint_w<=0){span(left,right);return;}
        int end=right<r.hint_x?right:r.hint_x;if(left<end)span(left,end);
        int start=left>r.hint_x+r.hint_w?left:r.hint_x+r.hint_w;if(start<right)span(start,right);
    };
    if(r.w<=4||y<r.y+2||y>=r.y+r.h-2)clipped(r.x,r.x+r.w);
    else{clipped(r.x,r.x+2);clipped(r.x+r.w-2,r.x+r.w);}
}
#endif
