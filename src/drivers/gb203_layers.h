#pragma once
#include "gb203_damage.h"
#include "../gui/window_alpha.h"

namespace nvidia::damage {
// Independent CPU readback oracle. A single output pixel depends on at most
// four more pixels in each direction per blur. Shrink the working set after
// each pane, including passes whose bounds only partially intersect it.
struct LayerSample {
    static constexpr int radius=4, side=2*radius*Stack::limit+1;
    uint32_t tile[side][side],horizontal[side][side];
    static int clamp(int x,unsigned l,unsigned r) {
        return x<int(l)?int(l):x>=int(r)?int(r)-1:x;
    }
    template<class Read> static unsigned average(Read read) {
        unsigned rb=0,g=0;
        for (int d=-radius;d<=radius;++d) {
            const unsigned v=read(d);
            rb+=v&0xff00ff;
            g+=(v>>8)&255;
        }
        return 0xff000000u|(((rb>>16)/9)<<16)|((g/9)<<8)|((rb&65535)/9);
    }
    uint32_t sample(const Rainbow& a,const uint32_t* snapshot,int x,int y,const LayerStore& store) {
        const auto& s=a.stack;
        auto foreground=[&](unsigned first,int u,int v) {
            for (unsigned i=first;i<s.count;++i)
                if (s.panes[i].contains(u,v)) return store.planes[i].frozen[v*width+u];
            return snapshot[v*stride+u];
        };
        int pad=radius*s.count;
        const int x0=x>pad?x-pad:0,y0=y>pad?y-pad:0;
        auto end_x=[&]{return x+pad<int(width)?x+pad:int(width)-1;};
        auto end_y=[&]{return y+pad<int(height)?y+pad:int(height)-1;};
        for (int v=y0;v<=end_y();++v) for (int u=x0;u<=end_x();++u) {
            const auto fg=foreground(0,u,v);
            tile[v-y0][u-x0]=a.intersects(u,v,u+1,v+1) ?
                window_source_over(fg,a.colors[(u+a.phase+a.bias)%720]) : 0xff000000u|fg;
        }
        for (unsigned i=0;i<s.count;++i) {
            const auto& p=s.panes[i];
            const int start=y-pad>0?y-pad:0,last=end_y();
            pad-=radius;
            if (p.mode==1) {
                for (int v=y-pad;v<=end_y();++v) for (int u=x-pad;u<=end_x();++u)
                    if (p.contains(u,v)) {
                        auto& dst=tile[v-y0][u-x0];
                        dst=window_source_over(foreground(i+1,u,v),dst);
                    }
                continue;
            }
            for (int v=start;v<=last;++v) for (int u=x-pad;u<=end_x();++u)
                if (p.contains(u,v))
                    horizontal[v-y0][u-x0]=average([&](int d){
                        return tile[v-y0][clamp(u+d,p.left,p.right)-x0];
                    });
            for (int v=y-pad;v<=end_y();++v) for (int u=x-pad;u<=end_x();++u)
                if (p.contains(u,v)) {
                    auto bg=average([&](int d){return horizontal[clamp(v+d,p.top,p.bottom)-y0][u-x0];});
                    tile[v-y0][u-x0]=window_source_over(foreground(i+1,u,v),bg);
                }
        }
        return tile[y-y0][x-x0];
    }
};
// Single presenter owns the oracle and checks the finished image before PUT.
static LayerSample layer_sample;
}
