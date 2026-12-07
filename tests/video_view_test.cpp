#include <cassert>
#include <cstdio>
#include <vector>
#include "user/video/view.h"
static uint32_t lerp(uint32_t a,uint32_t b,unsigned t){uint32_t p=0xff000000;for(unsigned c=0;c<3;++c)p|=((((a>>(c*8))&255)*(256-t)+((b>>(c*8))&255)*t)/256)<<(c*8);return p;}
int main(){
    assert(video_sample(0,2,4).at==0&&video_sample(0,2,4).weight==0);
    assert(video_sample(1,2,4).at==0&&video_sample(1,2,4).weight==64);
    assert(video_sample(2,2,4).at==0&&video_sample(2,2,4).weight==192);
    assert(video_sample(3,2,4).at==1&&video_sample(3,2,4).weight==0);
    int widths[]={480,600,800,1024,1366,1920,3840};int heights[]={320,400,520,768,768,1080,2160};
    for(unsigned i=0;i<7;++i)for(int full=0;full<2;++full){VideoLayout l(widths[i],heights[i],full);
        const VideoRect rects[]={l.viewport,l.panel,l.seek,l.play,l.stop,l.back,l.forward,l.volume,l.mute,l.full,l.empty_open};
        for(auto r:rects)assert(r.x>=0&&r.y>=0&&r.w>0&&r.h>0&&r.x+r.w<=widths[i]&&r.y+r.h<=heights[i]);
        assert(!l.play.hit(l.full.x,l.full.y));auto fit=video_fit(l.viewport,1280,720);
        assert(fit.x>=l.viewport.x&&fit.y>=l.viewport.y&&fit.x+fit.w<=l.viewport.x+l.viewport.w&&fit.y+fit.h<=l.viewport.y+l.viewport.h);
        assert((int64_t)fit.w*720-(int64_t)fit.h*1280<1280&&(int64_t)fit.w*720-(int64_t)fit.h*1280> -1280);
    }
    for(int sw:{1,2,3,7,32})for(int sh:{1,2,5,19})for(int dw:{1,3,4,9,35})for(int dh:{1,4,13}){
        std::vector<uint32_t>src(sw*sh);for(unsigned i=0;i<src.size();++i)src[i]=0xff000000|((i*82937)&0xffffff);
        int pitch=dw+6;std::vector<uint32_t>dst(pitch*(dh+4),0x12345678);VideoRect r{3,2,dw,dh};video_scale(dst.data(),pitch,r,src.data(),sw,sh);
        for(int y=0;y<dh+4;++y)for(int x=0;x<pitch;++x){
            if(!r.hit(x,y)){assert(dst[y*pitch+x]==0x12345678);continue;}
            auto a=video_sample(x-r.x,sw,dw),b=video_sample(y-r.y,sh,dh);unsigned nx=a.at+1<(unsigned)sw?a.at+1:a.at,ny=b.at+1<(unsigned)sh?b.at+1:b.at;
            uint32_t top=lerp(src[b.at*sw+a.at],src[b.at*sw+nx],a.weight),bottom=lerp(src[ny*sw+a.at],src[ny*sw+nx],a.weight);
            assert(dst[y*pitch+x]==lerp(top,bottom,b.weight));
        }
    }
    uint32_t checker[]={0xff000000,0xffffffff};uint32_t scaled[4];video_scale(scaled,4,{0,0,4,1},checker,2,1);
    assert(scaled[0]==checker[0]&&scaled[3]==checker[1]&&scaled[1]!=checker[0]&&scaled[2]!=checker[1]);
    puts("PASS: native-size exact pixels, filtered enlargement, SSE2/scalar bilinear equivalence, bounds/odd sizes and responsive control geometry");
}
