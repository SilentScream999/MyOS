#include "window_glass.h"
#include "alpha_simd.h"

namespace {
constexpr int taps=9, radius=4;

// Each pair of 16-bit lanes holds the red/blue or green/alpha sums of
// one pixel. The largest sum, 2295, fits both the lane and the exact
// reciprocal divide by nine below.
struct Sums { __m128i rb,ga; };
inline Sums channels(__m128i p){
    return {_mm_and_si128(p,_mm_set1_epi16(255)),_mm_srli_epi16(p,8)};
}
inline Sums add(Sums a,Sums b){return {_mm_add_epi16(a.rb,b.rb),_mm_add_epi16(a.ga,b.ga)};}
inline Sums sub(Sums a,Sums b){return {_mm_sub_epi16(a.rb,b.rb),_mm_sub_epi16(a.ga,b.ga)};}
inline __m128i means(Sums sums){
    auto reciprocal=_mm_set1_epi16(7282);
    auto rb=_mm_mulhi_epu16(sums.rb,reciprocal);
    auto ga=_mm_mulhi_epu16(sums.ga,reciprocal);
    return _mm_or_si128(_mm_set1_epi32(0xff000000),_mm_or_si128(rb,_mm_slli_epi16(ga,8)));
}
inline __m128i load_pixels(const uint32_t* p,int n){
    if(n>=4)return _mm_loadu_si128((const __m128i*)p);
    return _mm_setr_epi32(p[0],p[n>1?1:0],p[n>2?2:n-1],p[n-1]);
}
inline void store_pixels(uint32_t* p,int n,__m128i pixels){
    if(n>=4){_mm_storeu_si128((__m128i*)p,pixels);return;}
    for(int i=0;i<n;++i){p[i]=_mm_cvtsi128_si32(pixels);pixels=_mm_srli_si128(pixels,4);}
}

// Four adjacent outputs share eight of nine input pixels. Accumulate the
// entering-minus-leaving differences across the four lanes in two shifts.
inline __m128i prefix(__m128i delta,__m128i carry){
    delta=_mm_add_epi16(delta,_mm_slli_si128(delta,4));
    return _mm_add_epi16(carry,_mm_add_epi16(delta,_mm_slli_si128(delta,8)));
}
void horizontal(uint32_t* row,int width){
    auto edge=_mm_set1_epi32(row[0]);
    auto prev=edge,older=edge;
    auto right=_mm_set1_epi32(row[width-1]);
    Sums carry{};
    for(int x=-radius-1;x<radius;++x)
        carry=add(carry,channels(_mm_set1_epi32(row[x<0?0:x>=width?width-1:x])));
    auto current=load_pixels(row,width);
    for(int x=0;x<width;x+=4){
        auto next=x+4<width?load_pixels(row+x+4,width-x-4):right;
        auto leaving=_mm_or_si128(_mm_srli_si128(older,12),_mm_slli_si128(prev,4));
        auto delta=sub(channels(next),channels(leaving));
        Sums sum{prefix(delta.rb,carry.rb),prefix(delta.ga,carry.ga)};
        store_pixels(row+x,width-x,means(sum));
        carry={_mm_shuffle_epi32(sum.rb,255),_mm_shuffle_epi32(sum.ga,255)};
        older=prev;prev=current;current=next;
    }
}

template<bool tinted>
void vertical(uint32_t* pixels,int pitch,int width,int height,const GlassOverlay* overlay){
    constexpr int stripe=64;
    for(int x=0;x<width;x+=stripe){
        int count=width-x<stripe?width-x:stripe;
        int sx[stripe],previous_sy=-1;
        __m128i tint[stripe/4];
        if constexpr(tinted){
            for(int k=0;k<count;++k)
                sx[k]=((2LL*(overlay->offset_x+x+k)+1)*overlay->width)/(2LL*overlay->display_width);
            for(int k=count;k%4;++k)sx[k]=sx[count-1];
        }
        __m128i originals[taps][stripe/4];
        Sums sums[stripe/4]{};
        for(int i=0;i<taps;++i){
            int y=i-radius;
            auto* row=pixels+(y<0?0:y>=height?height-1:y)*pitch+x;
            for(int k=0;k<count;k+=4){
                auto p=load_pixels(row+k,count-k);
                originals[i][k/4]=p;sums[k/4]=add(sums[k/4],channels(p));
            }
        }
        int slot=0;
        for(int y=0;y<height;++y){
            if constexpr(tinted){
                int sy=((2LL*(overlay->offset_y+y)+1)*overlay->height)/(2LL*overlay->display_height);
                if(previous_sy!=sy){
                    const auto* row=overlay->pixels+(uint64_t)sy*overlay->pitch;
                    for(int k=0;k<count;k+=4)
                        tint[k/4]=_mm_setr_epi32(row[sx[k]],row[sx[k+1]],row[sx[k+2]],row[sx[k+3]]);
                    previous_sy=sy;
                }
            }
            int next=y+radius+1;
            auto* source=pixels+(next<height?next:height-1)*pitch+x;
            auto* dest=pixels+y*pitch+x;
            for(int k=0;k<count;k+=4){
                auto incoming=load_pixels(source+k,count-k);
                auto& outgoing=originals[slot][k/4];
                auto& sum=sums[k/4];
                auto color=means(sum);
                if constexpr(tinted)color=blend4(tint[k/4],color);
                store_pixels(dest+k,count-k,color);
                sum=add(sum,sub(channels(incoming),channels(outgoing)));
                outgoing=incoming;
            }
            if(++slot==taps)slot=0;
        }
    }
}
}

void window_glass_blur(uint32_t* pixels,int pitch,int width,int height,const GlassOverlay* overlay){
    if(width<=0||height<=0)return;
    for(int y=0;y<height;++y)horizontal(pixels+y*pitch,width);
    if(overlay)vertical<true>(pixels,pitch,width,height,overlay);
    else vertical<false>(pixels,pitch,width,height,nullptr);
}
