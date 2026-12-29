#include "alpha_renderer.h"
#include "window_alpha.h"
#include "alpha_simd.h"

uint64_t alpha_render(AlphaTarget target,AlphaSurface source,VisibleRect client,VisibleRect clip) {
    if(!target.pixels||!source.pixels||target.width<=0||target.height<=0||source.width<=0||source.height<=0||
       target.pitch<(int64_t)target.width*4||source.pitch<(int64_t)source.width*4||
       (target.pitch&3)||(source.pitch&3)||!visibility_valid(client))return 0;
    auto r=visibility_intersect(client,visibility_intersect(clip,{0,0,target.width,target.height}));
    if(!visibility_valid(r))return 0;
    int64_t width=(int64_t)client.x2-client.x1,height=(int64_t)client.y2-client.y1;
    if(width>16384||height>16384||source.width>16384||source.height>16384)return 0;
    auto source_y=[&](int y){return ((2*((int64_t)y-client.y1)+1)*source.height)/(2*height);};
    auto blend_row=[premultiplied=target.premultiplied](uint32_t* out,const uint32_t* in,int count){
        int x=0;
        for(;x+4<=count;x+=4){
            auto src=_mm_loadu_si128((const __m128i*)(in+x));
            if(_mm_movemask_epi8(_mm_cmpeq_epi32(_mm_srli_epi32(src,24),_mm_setzero_si128()))==65535)continue;
            _mm_storeu_si128((__m128i*)(out+x),blend4(src,_mm_loadu_si128((const __m128i*)(out+x)),premultiplied));
        }
        for(;x<count;++x){
            auto pixel=window_source_over(in[x],out[x]);
            if(premultiplied){
                const unsigned alpha=in[x]>>24;
                pixel=(pixel&0xffffffu)|((alpha+((out[x]>>24)*(255-alpha)+127)/255)<<24);
            }
            out[x]=pixel;
        }
    };
    // Reuse horizontally expanded pixels across destination rows sampling
    // the same source row. Scratch is private to each compositor worker.
    for(int y=r.y1;y<r.y2;){
        auto sy=source_y(y);
        const auto* row=(const uint32_t*)((const uint8_t*)source.pixels+sy*source.pitch);
        int end=y+1;
        while(end<r.y2&&source_y(end)==sy)++end;
        int64_t numerator=(2*((int64_t)r.x1-client.x1)+1)*source.width;
        int64_t denominator=2*width;
        int sx=numerator/denominator,step=source.width/width;
        int64_t remainder=numerator%denominator,advance=2*(source.width%width);
        for(int x=r.x1;x<r.x2;){
            alignas(16) uint32_t expanded[128];
            int count=r.x2-x;
            const uint32_t* in;
            if(width==source.width)in=row+(x-client.x1);
            else{
                if(count>128)count=128;
                for(int i=0;i<count;++i){
                    expanded[i]=row[sx];sx+=step;remainder+=advance;
                    if(remainder>=denominator){remainder-=denominator;++sx;}
                }
                in=expanded;
            }
            for(int dest_y=y;dest_y<end;++dest_y){
                auto* out=(uint32_t*)((uint8_t*)target.pixels+(uint64_t)dest_y*target.pitch);
                blend_row(out+x,in,count);
            }
            x+=count;
        }
        y=end;
    }
    return (uint64_t)(r.x2-r.x1)*(r.y2-r.y1);
}
