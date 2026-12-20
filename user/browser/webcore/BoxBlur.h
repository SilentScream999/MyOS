#pragma once
#include <stddef.h>
#include <stdint.h>
#include "BlurAverage.h"
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

#if defined(__SSE2__)
// A channel sum fits in 16 bits for kernels up to 257 pixels. Both
// horizontal output pairs and neighboring vertical columns use all eight lanes.
inline void wyzarBoxBlurNarrow(const uint8_t* source,uint8_t* target,unsigned divisor,
    int left,int right,int stride,int lineStride,int width,int height,bool duplicate)
{
    auto zero=_mm_setzero_si128();
    auto reciprocal=_mm_set1_epi16(uint16_t(65536/divisor));
    auto factor=_mm_set1_epi16(divisor);
    auto threshold=_mm_set1_epi16(divisor-1);
    if(stride==4){
        for(int y=0;y<height;++y){
            auto* input=source+size_t(y)*lineStride;
            auto* output=target+size_t(y)*lineStride;
            auto loadPair=[&](int64_t at){
                uint64_t word=0;
                if(at>=0 && at+1<width)__builtin_memcpy(&word,input+size_t(at)*4,8);
                else{
                    uint32_t low=0,high=0;
                    int64_t a=at,b=at+1;
                    if(duplicate){if(a<0)a=0;if(a>=width)a=width-1;if(b<0)b=0;if(b>=width)b=width-1;}
                    if(a>=0 && a<width)__builtin_memcpy(&low,input+size_t(a)*4,4);
                    if(b>=0 && b<width)__builtin_memcpy(&high,input+size_t(b)*4,4);
                    word=uint64_t(low)|(uint64_t(high)<<32);
                }
                return _mm_unpacklo_epi8(_mm_cvtsi64_si128(word),zero);
            };
            auto sum=zero;
            for(int k=-left;k<right;++k)sum=_mm_add_epi16(sum,loadPair(k));
            for(int64_t x=0;x<width;x+=2){
                auto quotient=_mm_mulhi_epu16(sum,reciprocal);
                auto remainder=_mm_sub_epi16(sum,_mm_mullo_epi16(quotient,factor));
                quotient=_mm_sub_epi16(quotient,_mm_cmpgt_epi16(remainder,threshold));
                uint64_t word=_mm_cvtsi128_si64(_mm_packus_epi16(quotient,zero));
                if(x+1<width)__builtin_memcpy(output+size_t(x)*4,&word,8);
                else __builtin_memcpy(output+size_t(x)*4,&word,4);
                sum=_mm_sub_epi16(sum,loadPair(x-left));
                sum=_mm_sub_epi16(sum,loadPair(x-left+1));
                sum=_mm_add_epi16(sum,loadPair(x+right));
                sum=_mm_add_epi16(sum,loadPair(x+right+1));
            }
        }
        return;
    }
    auto line=[&]<bool pair>(int y){
        constexpr size_t bytes=pair?8:4;
        auto* input=source+size_t(y)*lineStride;
        auto* output=target+size_t(y)*lineStride;
        auto load=[&](int at){
            uint64_t word=0;__builtin_memcpy(&word,input+size_t(at)*stride,bytes);
            return _mm_unpacklo_epi8(_mm_cvtsi64_si128(word),zero);
        };
        auto sum=zero;
        for(int k=-left;k<right;++k){
            int at=k;
            if(at<0){if(!duplicate)continue;at=0;}
            if(at>=width){if(!duplicate)continue;at=width-1;}
            sum=_mm_add_epi16(sum,load(at));
        }
        for(int x=0;x<width;++x){
            auto quotient=_mm_mulhi_epu16(sum,reciprocal);
            auto remainder=_mm_sub_epi16(sum,_mm_mullo_epi16(quotient,factor));
            quotient=_mm_sub_epi16(quotient,_mm_cmpgt_epi16(remainder,threshold));
            uint64_t word=_mm_cvtsi128_si64(_mm_packus_epi16(quotient,zero));
            __builtin_memcpy(output+size_t(x)*stride,&word,bytes);
            int departing=x-left;
            if(departing>=0||duplicate){
                if(departing<0)departing=0;
                sum=_mm_sub_epi16(sum,load(departing));
            }
            int64_t arriving=int64_t(x)+right;
            if(arriving<width||duplicate){
                if(arriving>=width)arriving=width-1;
                sum=_mm_add_epi16(sum,load(int(arriving)));
            }
        }
    };
    int y=0;
    if(lineStride==4 && stride>=8)
        for(;y+1<height;y+=2)line.template operator()<true>(y);
    for(;y<height;++y)line.template operator()<false>(y);
}
#endif

// Validate both strided buffers once, then average four channels together.
// Unsupported layouts retain WebKit's checked scalar implementation.
inline bool wyzarBoxBlur(const uint8_t* source,size_t sourceBytes,uint8_t* target,size_t targetBytes,
    unsigned divisor,int left,int right,int stride,int lineStride,int width,int height,bool duplicate)
{
#if defined(__SSE2__)
    if(!source||!target||source==target||!divisor||divisor>32767||left<0||right<=0||
        uint64_t(left)+unsigned(right)!=divisor||stride<=0||lineStride<=0||width<=0||height<=0)return false;
    uint64_t end=uint64_t(height-1)*unsigned(lineStride)+uint64_t(width-1)*unsigned(stride)+4;
    if(end>sourceBytes||end>targetBytes)return false;
    if(divisor>1 && divisor<=257){
        wyzarBoxBlurNarrow(source,target,divisor,left,right,stride,lineStride,width,height,duplicate);
        return true;
    }
    auto zero=_mm_setzero_si128();
    auto reciprocal=_mm_set1_epi32(uint32_t((uint64_t{1}<<32)/divisor));
    auto factor=_mm_set1_epi32(divisor);
    auto threshold=_mm_set1_epi32(divisor-1);
    auto load=[&](const uint8_t* pixel){
        uint32_t word;__builtin_memcpy(&word,pixel,4);
        return _mm_unpacklo_epi16(_mm_unpacklo_epi8(_mm_cvtsi32_si128(word),zero),zero);
    };
    auto average=[&](__m128i sum){
        auto even=_mm_srli_epi64(_mm_mul_epu32(sum,reciprocal),32);
        auto odd=_mm_srli_epi64(_mm_mul_epu32(_mm_srli_si128(sum,4),reciprocal),32);
        auto quotient=_mm_unpacklo_epi32(_mm_shuffle_epi32(even,_MM_SHUFFLE(2,0,2,0)),
            _mm_shuffle_epi32(odd,_MM_SHUFFLE(2,0,2,0)));
        // Each quotient is at most 255. Two signed 16-bit products per
        // 32-bit lane therefore compute quotient*divisor exactly.
        auto remainder=_mm_sub_epi32(sum,_mm_madd_epi16(quotient,factor));
        quotient=_mm_sub_epi32(quotient,_mm_cmpgt_epi32(remainder,threshold));
        return uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(_mm_packs_epi32(quotient,zero),zero)));
    };
    for(int y=0;y<height;++y){
        auto* input=source+size_t(y)*lineStride;
        auto* output=target+size_t(y)*lineStride;
        if(divisor==1){
            for(int x=0;x<width;++x)__builtin_memcpy(output+size_t(x)*stride,input+size_t(x)*stride,4);
            continue;
        }
        auto sum=zero;
        for(int k=-left;k<right;++k){
            int at=k;
            if(at<0){if(!duplicate)continue;at=0;}
            if(at>=width){if(!duplicate)continue;at=width-1;}
            sum=_mm_add_epi32(sum,load(input+size_t(at)*stride));
        }
        for(int x=0;x<width;++x){
            auto value=average(sum);__builtin_memcpy(output+size_t(x)*stride,&value,4);
            int departing=x-left;
            if(departing>=0||duplicate){
                if(departing<0)departing=0;
                sum=_mm_sub_epi32(sum,load(input+size_t(departing)*stride));
            }
            // Avoid signed overflow on the final shifted window.
            int64_t arriving=int64_t(x)+right;
            if(arriving<width||duplicate){
                if(arriving>=width)arriving=width-1;
                sum=_mm_add_epi32(sum,load(input+size_t(arriving)*stride));
            }
        }
    }
    return true;
#else
    return false;
#endif
}
