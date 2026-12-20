#pragma once
#include <stddef.h>
#include <stdint.h>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

// Equality for image pixels only. Read full vectors only inside both spans.
inline bool wyzarRasterEqual(const void* first,const void* second,size_t length){
    auto* a=static_cast<const uint8_t*>(first);
    auto* b=static_cast<const uint8_t*>(second);
#if defined(__SSE2__)
    while(length>=32){
        auto lo=_mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a)),
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(b)));
        auto hi=_mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a+16)),
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(b+16)));
        if(_mm_movemask_epi8(_mm_and_si128(lo,hi))!=65535)return false;
        a+=32;b+=32;length-=32;
    }
    if(length>=16){
        if(_mm_movemask_epi8(_mm_cmpeq_epi8(
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(a)),
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(b))))!=65535)return false;
        a+=16;b+=16;length-=16;
    }
#endif
    for(size_t i=0;i<length;++i)if(a[i]!=b[i])return false;
    return true;
}
