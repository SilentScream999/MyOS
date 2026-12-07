#ifndef WYZAR_VIDEO_VIEW_H
#define WYZAR_VIDEO_VIEW_H
#include <stdint.h>
#include <emmintrin.h>
struct VideoRect{int x,y,w,h;bool hit(int px,int py)const{return px>=x&&py>=y&&px<x+w&&py<y+h;}};
struct VideoLayout{
    VideoRect viewport,open,empty_open,panel,seek,play,stop,back,forward,mute,volume,full;
    VideoLayout(int w,int h,bool fullscreen){
        viewport=fullscreen?VideoRect{0,0,w,h}:VideoRect{0,56,w,h-160};
        int empty_y=fullscreen?0:viewport.y,empty_h=fullscreen?h-132:viewport.h;
        open={w-116,12,96,32};empty_open={w/2-76,empty_y+empty_h/2+44,152,38};
        if(empty_open.y+empty_open.h>empty_y+empty_h-8)empty_open.y=empty_y+empty_h-empty_open.h-8;
        int pw=fullscreen?(w>848?800:w-48):w,px=(w-pw)/2,py=fullscreen?h-124:h-104;
        panel={px,py,pw,104};seek={px+24,py+26,pw-48,18};
        stop={px+20,py+54,32,34};back={px+58,py+54,32,34};play={px+98,py+48,44,44};forward={px+150,py+54,32,34};
        full={px+pw-56,py+54,32,34};mute={px+pw-190,py+54,30,34};volume={px+pw-150,py+60,78,22};
    }
};
static VideoRect video_fit(VideoRect area,int sw,int sh){
    if(sw<1||sh<1||area.w<1||area.h<1)return {area.x,area.y,0,0};
    int w=area.w,h=(int64_t)sh*w/sw;if(h>area.h){h=area.h;w=(int64_t)sw*h/sh;}
    if(w<1)w=1;if(h<1)h=1;return {area.x+(area.w-w)/2,area.y+(area.h-h)/2,w,h};
}
struct VideoSample{unsigned at,weight;};
static VideoSample video_sample(unsigned p,unsigned source,unsigned dest){
    int64_t q=int64_t((2ull*p+1)*source*128/dest)-128;
    if(q<0)return {0,0};if(q>=int64_t(source-1)*256)return {source-1,0};return {(unsigned)(q/256),(unsigned)(q%256)};
}
static __m128i video_lerp(__m128i a,__m128i b,__m128i lo,__m128i hi){
    __m128i z=_mm_setzero_si128(),base=_mm_set1_epi16(256);
    __m128i l=_mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(a,z),_mm_sub_epi16(base,lo)),_mm_mullo_epi16(_mm_unpacklo_epi8(b,z),lo)),8);
    __m128i h=_mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(a,z),_mm_sub_epi16(base,hi)),_mm_mullo_epi16(_mm_unpackhi_epi8(b,z),hi)),8);
    return _mm_packus_epi16(l,h);
}
static uint32_t video_lerp_pixel(uint32_t a,uint32_t b,unsigned t){
    uint32_t rb=(((a&0xff00ff)*(256-t)+(b&0xff00ff)*t)>>8)&0xff00ff;
    uint32_t g=(((a&0xff00)*(256-t)+(b&0xff00)*t)>>8)&0xff00;return 0xff000000|rb|g;
}
static void video_scale_row(uint32_t*out,const uint32_t*src,unsigned sw,unsigned dw,const VideoSample*map){
    unsigned x=0;for(;x+4<=dw;x+=4){
        unsigned a=map[x].at,b=map[x+1].at,c=map[x+2].at,d=map[x+3].at;
        __m128i A=_mm_setr_epi32(src[a],src[b],src[c],src[d]);
        __m128i B=_mm_setr_epi32(src[a+1<sw?a+1:a],src[b+1<sw?b+1:b],src[c+1<sw?c+1:c],src[d+1<sw?d+1:d]);
        unsigned p=map[x].weight,q=map[x+1].weight,r=map[x+2].weight,s=map[x+3].weight;
        __m128i lo=_mm_setr_epi16(p,p,p,p,q,q,q,q),hi=_mm_setr_epi16(r,r,r,r,s,s,s,s);
        _mm_storeu_si128((__m128i*)(out+x),video_lerp(A,B,lo,hi));
    }
    for(;x<dw;++x){unsigned a=map[x].at;out[x]=video_lerp_pixel(src[a],src[a+1<sw?a+1:a],map[x].weight);}
}
// Two cached horizontal rows; original-size display is a byte-exact copy.
static void video_scale(uint32_t*dst,int pitch,VideoRect r,const uint32_t*src,int sw,int sh){
    if(!r.w||!r.h||r.w>3840)return;
    if(r.w==sw&&r.h==sh){for(int y=0;y<sh;++y)__builtin_memcpy(dst+(r.y+y)*pitch+r.x,src+y*sw,sw*4);return;}
    static VideoSample map[3840];static uint32_t rows[2][3840];int tags[2]={-1,-1};
    for(int x=0;x<r.w;++x)map[x]=video_sample(x,sw,r.w);
    for(int y=0;y<r.h;++y){VideoSample sy=video_sample(y,sh,r.h);unsigned next=sy.at+1<(unsigned)sh?sy.at+1:sy.at;
        int a=tags[0]==(int)sy.at?0:tags[1]==(int)sy.at?1:-1;
        if(a<0){a=tags[0]==(int)next?1:0;video_scale_row(rows[a],src+sy.at*sw,sw,r.w,map);tags[a]=sy.at;}
        int b=tags[0]==(int)next?0:tags[1]==(int)next?1:-1;
        if(b<0){b=1-a;video_scale_row(rows[b],src+next*sw,sw,r.w,map);tags[b]=next;}
        auto*out=dst+(r.y+y)*pitch+r.x;__m128i weight=_mm_set1_epi16(sy.weight);int x=0;
        for(;x+4<=r.w;x+=4)_mm_storeu_si128((__m128i*)(out+x),video_lerp(_mm_loadu_si128((__m128i*)(rows[a]+x)),_mm_loadu_si128((__m128i*)(rows[b]+x)),weight,weight));
        for(;x<r.w;++x)out[x]=video_lerp_pixel(rows[a][x],rows[b][x],sy.weight);
    }
}
#endif
