#pragma once
#include <emmintrin.h>

static inline __m128i blend4(__m128i src,__m128i dst,bool premultiplied=false) {
    auto zero=_mm_setzero_si128(),max=_mm_set1_epi16(255),bias=_mm_set1_epi16(128);
    auto lo=_mm_unpacklo_epi8(src,zero),hi=_mm_unpackhi_epi8(src,zero);
    auto a0=_mm_shufflehi_epi16(_mm_shufflelo_epi16(lo,255),255);
    auto a1=_mm_shufflehi_epi16(_mm_shufflelo_epi16(hi,255),255);
    auto d0=_mm_mullo_epi16(_mm_unpacklo_epi8(dst,zero),_mm_sub_epi16(max,a0));
    auto d1=_mm_mullo_epi16(_mm_unpackhi_epi8(dst,zero),_mm_sub_epi16(max,a1));
    // Exact round-to-nearest divide by 255 for products in [0,65025].
    d0=_mm_add_epi16(d0,bias);d1=_mm_add_epi16(d1,bias);
    d0=_mm_srli_epi16(_mm_add_epi16(d0,_mm_srli_epi16(d0,8)),8);
    d1=_mm_srli_epi16(_mm_add_epi16(d1,_mm_srli_epi16(d1,8)),8);
    auto result=_mm_packus_epi16(_mm_add_epi16(lo,d0),_mm_add_epi16(hi,d1));
    if(!premultiplied)result=_mm_or_si128(result,_mm_set1_epi32(0xff000000));
    // Preserve destination for alpha zero, including malformed nonzero RGB.
    auto transparent=_mm_cmpeq_epi32(_mm_srli_epi32(src,24),zero);
    return _mm_or_si128(_mm_and_si128(transparent,dst),_mm_andnot_si128(transparent,result));
}
