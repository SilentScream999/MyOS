#include <cassert>
#include <cstdio>
#include <vector>
#include "user/snip_selection.h"
int main(){
    constexpr int w=3840,h=2160;std::vector<uint32_t> original(w*h),screen(w*h);
    for(unsigned i=0;i<original.size();++i){original[i]=0xff000000|(i*71&0xffffff);screen[i]=snip_dim(original[i]);}
    SnipRepair repair;SnipRect old{},next{},hint{0,0,0,0};unsigned steps=0;uint64_t damage=0;
    for(auto point:{SnipRect{100,200,3000,1700},SnipRect{100,200,2600,1300},SnipRect{0,0,w,h},SnipRect{0,0,1,1},SnipRect{0,0,0,0}}){
        next=point;repair.begin(old,next,w,h);uint64_t touched=0;
        while(repair.pending()){unsigned n=repair.step(screen.data(),original.data(),w,hint,[&](SnipRect r){assert(r.x>=0&&r.y>=0&&r.x+r.w<=w&&r.y+r.h<=h);damage+=(uint64_t)r.w*r.h;});assert(n&&n<=16384);touched+=n;++steps;}
        assert(touched<=8ull*(w+h)+32);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){bool edge=next.contains(x,y)&&(x<next.x+2||x>=next.x+next.w-2||y<next.y+2||y>=next.y+next.h-2);
            assert(screen[(uint64_t)y*w+x]==(edge?0xffe7d9ff:snip_dim(original[(uint64_t)y*w+x])));}
        old=next;
    }
    auto r=snip_region(w+50,h+50,-40,-30,w,h);assert(r.x==0&&r.y==0&&r.w==w&&r.h==h);
    printf("PASS: 4K cached overlay, exact perimeter repairs, <=16K-pixel steps (%u steps, %llu damaged pixels), clamped reverse selection\n",steps,(unsigned long long)damage);
}
