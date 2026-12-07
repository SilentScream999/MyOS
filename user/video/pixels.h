#ifndef WYZAR_VIDEO_PIXELS_H
#define WYZAR_VIDEO_PIXELS_H
#include <stdint.h>
#include <emmintrin.h>
// Four BGRA pixels per SSE2 batch. Integer coefficients and rounding match
// the scalar converter, including limited/full range and BT.601/BT.709.
static void video_convert_row(uint32_t*out,int width,const unsigned*map,const uint8_t*y,const uint8_t*u,const uint8_t*v,
                             int yo,int ym,int rv,int gu,int gv,int bu){
    __m128i zero=_mm_setzero_si128(),bias=_mm_set1_epi32(128),alpha=_mm_set1_epi8(-1);
    __m128i red=_mm_setr_epi16(ym,rv,ym,rv,ym,rv,ym,rv);
    __m128i blue=_mm_setr_epi16(ym,bu,ym,bu,ym,bu,ym,bu);
    __m128i green=_mm_setr_epi16(-gu,-gv,-gu,-gv,-gu,-gv,-gu,-gv);
    __m128i lum=_mm_setr_epi16(ym,0,ym,0,ym,0,ym,0);
    int x=0;
    for(;x+4<=width;x+=4){__m128i Y,U,V;
        if(!map){
            uint32_t yy;__builtin_memcpy(&yy,y+x,4);
            Y=_mm_sub_epi16(_mm_unpacklo_epi8(_mm_cvtsi32_si128(yy),zero),_mm_set1_epi16(yo));
            __m128i uu=_mm_cvtsi32_si128(u[x/2]|(unsigned(u[x/2+1])<<8));
            __m128i vv=_mm_cvtsi32_si128(v[x/2]|(unsigned(v[x/2+1])<<8));
            U=_mm_sub_epi16(_mm_unpacklo_epi8(_mm_unpacklo_epi8(uu,uu),zero),_mm_set1_epi16(128));
            V=_mm_sub_epi16(_mm_unpacklo_epi8(_mm_unpacklo_epi8(vv,vv),zero),_mm_set1_epi16(128));
        }else{unsigned a=map[x],b=map[x+1],c=map[x+2],d=map[x+3];
            Y=_mm_setr_epi16((int)y[a]-yo,(int)y[b]-yo,(int)y[c]-yo,(int)y[d]-yo,0,0,0,0);
            U=_mm_setr_epi16((int)u[a/2]-128,(int)u[b/2]-128,(int)u[c/2]-128,(int)u[d/2]-128,0,0,0,0);
            V=_mm_setr_epi16((int)v[a/2]-128,(int)v[b/2]-128,(int)v[c/2]-128,(int)v[d/2]-128,0,0,0,0);}
        __m128i R=_mm_madd_epi16(_mm_unpacklo_epi16(Y,V),red);
        __m128i B=_mm_madd_epi16(_mm_unpacklo_epi16(Y,U),blue);
        __m128i G=_mm_add_epi32(_mm_madd_epi16(_mm_unpacklo_epi16(Y,zero),lum),_mm_madd_epi16(_mm_unpacklo_epi16(U,V),green));
        R=_mm_srai_epi32(_mm_add_epi32(R,bias),8);G=_mm_srai_epi32(_mm_add_epi32(G,bias),8);B=_mm_srai_epi32(_mm_add_epi32(B,bias),8);
        R=_mm_packus_epi16(_mm_packs_epi32(R,zero),zero);G=_mm_packus_epi16(_mm_packs_epi32(G,zero),zero);B=_mm_packus_epi16(_mm_packs_epi32(B,zero),zero);
        _mm_storeu_si128((__m128i*)(out+x),_mm_unpacklo_epi16(_mm_unpacklo_epi8(B,G),_mm_unpacklo_epi8(R,alpha)));
    }
    for(;x<width;++x){unsigned s=map?map[x]:x;int Y=((int)y[s]-yo)*ym,U=(int)u[s/2]-128,V=(int)v[s/2]-128;
        int r=(Y+rv*V+128)>>8,g=(Y-gu*U-gv*V+128)>>8,b=(Y+bu*U+128)>>8;
        r=r<0?0:r>255?255:r;g=g<0?0:g>255?255:g;b=b<0?0:b>255?255:b;out[x]=0xff000000u|(r<<16)|(g<<8)|b;}
}
#endif
