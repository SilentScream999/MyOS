#include "src/gui/window_glass.h"
#include "src/gui/window_alpha.h"
#include <algorithm>
#include <cassert>
#include <vector>

int main(){
    for(int width: {1,2,3,4,5,8,15,16,17,37,63,64,65,127,130})for(int height: {1,4,9,23}){
        int pitch=width+7;
        std::vector<uint32_t> original(pitch*(height+2),0xbeefcafe);
        int origin=pitch+2;
        for(int y=0;y<height;++y)for(int x=0;x<width;++x)
            original[origin+y*pitch+x]=0xff000000u|((x*1757u+y*902945u)&0xffffffu);
        auto actual=original,reference=original;
        window_glass_blur(actual.data()+origin,pitch,width,height);
        for(int axis=0;axis<2;++axis){
            auto input=reference;
            for(int y=0;y<height;++y)for(int x=0;x<width;++x){
                uint32_t mean=0xff000000;
                for(int shift: {0,8,16}){
                    unsigned sum=0;
                    for(int k=-4;k<=4;++k){
                        int sy=std::clamp(y+(axis?k:0),0,height-1);
                        int sx=std::clamp(x+(axis?0:k),0,width-1);
                        sum+=(input[origin+sy*pitch+sx]>>shift)&255;
                    }
                    mean|=(sum/9)<<shift;
                }
                reference[origin+y*pitch+x]=mean;
            }
        }
        assert(actual==reference);
        // A partially offscreen, scaled client. Include opaque, transparent
        // and half-alpha texels, odd-width SIMD tails, and padded source rows.
        constexpr int sw=11,sh=8,sp=13;
        uint32_t tint[sh*sp]{};
        for(int j=0;j<sh;++j)for(int i=0;i<sw;++i)
            tint[j*sp+i]=i%3==0?0:i%3==1?0xff804020:0x80301000u+j;
        GlassOverlay overlay{tint,sw,sh,sp,width+5,height+7,3,4};
        actual=original;
        window_glass_blur(actual.data()+origin,pitch,width,height,&overlay);
        for(int y=0;y<height;++y)for(int x=0;x<width;++x){
            int sy=((2*(y+4)+1)*sh)/(2*(height+7));
            int sx=((2*(x+3)+1)*sw)/(2*(width+5));
            auto& dest=reference[origin+y*pitch+x];
            dest=window_source_over(tint[sy*sp+sx],dest);
        }
        assert(actual==reference);
    }
}
