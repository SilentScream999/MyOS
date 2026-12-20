#include <cassert>
#include <cstdint>
#include <cstdio>
#include <climits>
#include <initializer_list>
#include <vector>
#include <algorithm>
#include "user/browser/webcore/BoxBlur.h"
#include "user/browser/webcore/BlurMemo.h"
#include "user/browser/webcore/BlurAverage.h"
int main(){
    for(uint32_t divisor=1;divisor<=512;++divisor){
        WyzarBlurAverage average(divisor);
        for(uint32_t sum=0;sum<=255*divisor;++sum)assert(average(sum)==sum/divisor);
        for(uint32_t value:{UINT32_MAX,UINT32_MAX-1,UINT32_MAX/2,divisor-1,divisor})
            assert(average(value)==value/divisor);
    }
    for(unsigned length=0;length<128;++length){
        std::vector<uint8_t> a(length+2,0x75),b=a;
        assert(wyzarRasterEqual(a.data()+1,b.data()+1,length));
        for(unsigned i=0;i<length;++i){
            b[1+i]^=1;
            assert(!wyzarRasterEqual(a.data()+1,b.data()+1,length));
            b[1+i]^=1;
        }
    }
    uint32_t state=1234567;
    for(unsigned i=0;i<1000000;++i){
        state=state*1664525u+1013904223u;uint32_t divisor=state|1;
        state=state*1664525u+1013904223u;uint32_t sum=state;
        assert(WyzarBlurAverage(divisor)(sum)==sum/divisor);
    }
    uint32_t random=17;
    auto next=[&](){random=random*1664525u+1013904223u;return random;};
    for(unsigned trial=0;trial<600;++trial){
        int w=1+next()%35,h=1+next()%29;
        unsigned divisor=trial<300?1+next()%43:trial<500?1+next()%513:257;
        int left=trial%2?(divisor-1)/2:divisor/2,right=divisor-left;
        std::vector<uint8_t> source(w*h*4+2),actual(source.size(),0xa5),expected=actual;
        for(auto& byte:source)byte=next()>>24;
        for(bool vertical:{false,true})for(bool duplicate:{false,true}){
            int width=vertical?h:w,height=vertical?w:h;
            int stride=vertical?w*4:4,lineStride=vertical?4:w*4;
            for(int y=0;y<height;++y)for(int x=0;x<width;++x)for(int channel=0;channel<4;++channel){
                unsigned sum=0;
                for(int k=-left;k<right;++k){
                    int at=x+k;
                    if(at<0||at>=width){if(!duplicate)continue;at=std::clamp(at,0,width-1);}
                    sum+=source[1+y*lineStride+at*stride+channel];
                }
                expected[1+y*lineStride+x*stride+channel]=sum/divisor;
            }
            assert(wyzarBoxBlur(source.data()+1,w*h*4,actual.data()+1,w*h*4,
                divisor,left,right,stride,lineStride,width,height,duplicate));
            assert(actual==expected);
            assert(!wyzarBoxBlur(source.data()+1,w*h*4-1,actual.data()+1,w*h*4,
                divisor,left,right,stride,lineStride,width,height,duplicate));
        }
    }

    {
        WyzarBlurMemo memo;
        WyzarBlurMemo::Key key{8,8,12,14,0,0};
        std::vector<uint8_t> input(8*8*4),pixels;
        for(auto& value:input)value=next()>>24;
        unsigned calls=0;
        auto compute=[&](){++calls;for(auto& value:pixels)value^=0x55;return true;};
        pixels=input;assert(memo.apply(pixels.data(),pixels.size(),key,compute));
        auto expected=pixels;
        pixels=input;assert(memo.apply(pixels.data(),pixels.size(),key,compute));
        assert(pixels==expected && calls==1 && memo.hits==1);
        // Changing any key field or a single input byte must recompute.
        for(unsigned field=0;field<6;++field){
            auto changed=key;
            if(field==0){changed.width=4;changed.height=16;}
            if(field==1){changed.width=16;changed.height=4;}
            if(field==2)++changed.x;
            if(field==3)++changed.y;
            if(field==4)++changed.alpha;
            if(field==5)++changed.edge;
            pixels=input;auto before=calls;
            assert(memo.apply(pixels.data(),pixels.size(),changed,compute) && calls==before+1);
        }
        pixels=input;pixels[17]^=1;auto mutated=pixels;
        auto before=calls;
        assert(memo.apply(pixels.data(),pixels.size(),key,compute) && calls==before+1);
        for(auto& value:mutated)value^=0x55;
        assert(pixels==mutated);
        pixels=input;key.x=222;
        assert(!memo.apply(pixels.data(),pixels.size(),key,[](){return false;}));
        before=calls;pixels=input;
        assert(memo.apply(pixels.data(),pixels.size(),key,compute) && calls==before+1);
        // Two distinct images remain reusable, independent of their addresses.
        auto second=input;second[0]^=2;
        pixels=second;assert(memo.apply(pixels.data(),pixels.size(),key,compute));
        before=calls;
        pixels=input;assert(memo.apply(pixels.data(),pixels.size(),key,compute));
        assert(pixels==expected && calls==before);
        pixels=second;assert(memo.apply(pixels.data(),pixels.size(),key,compute));
        assert(calls==before);
        std::vector<uint8_t> large(WyzarBlurMemo::imageLimit+4);
        assert(memo.apply(large.data(),large.size(),key,[](){return true;}));
        assert(memo.skipped==1);
    }
    puts("PASS: bounded blur reuse, exact pixel/parameter keys, eviction, failed computations and oversized bypass");
    puts("PASS: strided SSE2 blur equals scalar convolution, clipped/duplicated edges, unaligned buffers and bounds");
    puts("PASS: exact blur averaging across channel sums, boundaries and large divisors");
}
