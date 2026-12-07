#include <cassert>
#include <cstdint>
#include <cstdio>
#include "user/video/pixels.h"
static int clip(int x){return x<0?0:x>255?255:x;}
int main(){
    uint8_t y[1920],u[960],v[960];unsigned map[800];uint32_t out[802];unsigned seed=1;
    for(auto&value:y){seed=seed*1664525+1013904223;value=seed>>24;}
    for(auto&value:u){seed=seed*1664525+1013904223;value=seed>>24;}
    for(auto&value:v){seed=seed*1664525+1013904223;value=seed>>24;}
    for(unsigned i=0;i<800;++i)map[i]=(i*997)%1920;
    int widths[]={1,3,4,7,799,800};
    for(int original=0;original<2;++original)for(int full=0;full<2;++full)for(int bt709=0;bt709<2;++bt709)for(int width:widths){
        int ym=full?256:298,yo=full?0:16,rv=bt709?(full?403:459):(full?359:409);
        int gu=bt709?(full?48:55):(full?88:100),gv=bt709?(full?120:136):(full?183:208),bu=bt709?(full?475:541):(full?454:516);
        out[0]=out[width+1]=0x12345678;
        video_convert_row(out+1,width,original?nullptr:map,y,u,v,yo,ym,rv,gu,gv,bu);
        assert(out[0]==0x12345678&&out[width+1]==0x12345678);
        for(int x=0;x<width;++x){unsigned s=original?x:map[x];int Y=(int(y[s])-yo)*ym,U=int(u[s/2])-128,V=int(v[s/2])-128;
            uint32_t ref=0xff000000u|(clip((Y+rv*V+128)>>8)<<16)|(clip((Y-gu*U-gv*V+128)>>8)<<8)|clip((Y+bu*U+128)>>8);
            assert(out[x+1]==ref);}
    }
    puts("PASS: SSE2/scalar pixel equivalence, BT.601/709, full/limited range, unaligned output and short tails");
}
