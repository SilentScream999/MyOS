#ifndef WYZAR_SNIP_SELECTION_H
#define WYZAR_SNIP_SELECTION_H
#include <stdint.h>
struct SnipRect {
    int x,y,w,h;
    bool contains(int px,int py)const{return px>=x&&py>=y&&px<x+w&&py<y+h;}
};
static SnipRect snip_region(int ax,int ay,int bx,int by,int width,int height){
    auto clamp=[](int v,int limit){return v<0?0:v>limit?limit:v;};
    ax=clamp(ax,width);ay=clamp(ay,height);bx=clamp(bx,width);by=clamp(by,height);
    return {ax<bx?ax:bx,ay<by?ay:by,ax<bx?bx-ax:ax-bx,ay<by?by-ay:ay-by};
}
static uint32_t snip_dim(uint32_t color){return 0xff000000|((color&0x00fefefe)>>1);}
// Only the old/new two-pixel outlines need repair. Work is proportional to
// perimeter, never the area inside the selected rectangle.
struct SnipRepair {
    SnipRect rects[8],target{};unsigned count=0,index=0;int row=0,column=0;
    bool pending()const{return index<count;}
    void outline(SnipRect r,int width,int height){
        if(r.w<1||r.h<1)return;
        SnipRect strips[]={{r.x,r.y,r.w,2},{r.x,r.y+r.h-2,r.w,2},
            {r.x,r.y,2,r.h},{r.x+r.w-2,r.y,2,r.h}};
        for(auto s:strips){int right=s.x+s.w,bottom=s.y+s.h;
            if(s.x<0)s.x=0;if(s.y<0)s.y=0;if(right>width)right=width;if(bottom>height)bottom=height;
            s.w=right-s.x;s.h=bottom-s.y;if(s.w>0&&s.h>0)rects[count++]=s;}
    }
    void begin(SnipRect old,SnipRect next,int width,int height){
        count=index=0;row=column=0;target=next;outline(old,width,height);outline(next,width,height);
    }
    template<class Damage> unsigned step(uint32_t* dest,const uint32_t* original,int width,SnipRect hint,Damage damage){
        unsigned work=0;
        while(pending()&&work<16384){auto r=rects[index];int first_row=row;
            if(work+(unsigned)r.w>16384)break;
            // Rows are <=3840 pixels; finish complete rows for exact damage.
            do{
                int y=r.y+row;
                for(int x=r.x;x<r.x+r.w;++x){
                    if(!hint.contains(x,y)){
                        bool border=target.contains(x,y)&&(x<target.x+2||x>=target.x+target.w-2||y<target.y+2||y>=target.y+target.h-2);
                        dest[(uint64_t)y*width+x]=border?0xffe7d9ff:snip_dim(original[(uint64_t)y*width+x]);
                    }
                }
                work+=r.w;++row;
            }while(row<r.h&&work+(unsigned)r.w<=16384);
            damage(SnipRect{r.x,r.y+first_row,r.w,row-first_row});
            if(row==r.h){++index;row=0;}
        }
        return work;
    }
};
#endif
