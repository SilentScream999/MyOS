#include <cassert>
#include <initializer_list>
#include <cstdio>
#include <cstring>
#include "src/drivers/gpu_avc_probe.h"
int main(int argc,char** argv){
    using namespace avc_probe;
    static_assert(__builtin_offsetof(WyzAvc,cabac)==84 && WYZ_AVC_V1_SIZE==88 && sizeof(WyzAvc)==96);
    static uint8_t tiled[surface],linear[surface+1];
    for(Picture pic: {Picture{1920,1088,0},Picture{1280,720,0},Picture{144,48,0}}){
        for(unsigned i=0;i<surface;++i)tiled[i]=(i*2654435761u)>>24;
        memset(linear,0,sizeof(linear));
        detile(linear+1,tiled,pic);
        for(unsigned y=0;y<pic.h*3/2;++y){
            unsigned row=y<pic.h?y:pic.uv()+y-pic.h;
            for(unsigned x=0;x<pic.w;++x){
                unsigned off=row/32*pic.pitch()*32+x/128*4096+(x%128/16)*512+row%32*16+x%16;
                assert(linear[1+y*pic.w+x]==tiled[off]);
            }
        }
    }
    unsigned regs[64]{},words[1024]{};
    GpuRing r{};r.cpu=words;r.regs=regs;r.size=4096;r.tail=32;r.ready=true;
    assert(!emit(r,0xfffff000));
    assert(emit(r,0x20000000));
    assert(words[8+11+1]==0x20000000+output && words[8+79+1]==0x20000000);
    assert(words[8+300]==0x71280005 && words[8+301]==390);
    // Runtime parameters for the verified boot streams must produce the
    // same command words, including references and alternating surfaces.
    for(unsigned n=0;n<4;++n){
        Picture pic{1920,1088,n};
        WyzAvc job{};
        job.direct=1;job.log2_frame=4;job.number=n;job.init_qp=26;
        job.qp=n?27:26;job.bits=24;job.predicted=n!=0;
        unsigned expected[1024]{};
        r.tail=32;assert(emit(r,0x20000000,pic,512));
        memcpy(expected,words,r.tail);
        unsigned end=r.tail;
        memset(words,0,sizeof(words));r.tail=32;
        assert(emit(r,0x20000000,pic,512,&job));
        assert(r.tail==end&&!memcmp(expected,words,end));
        job.cabac=job.transform8=1;job.cabac_init=n?2:0;
        r.tail=32;assert(emit(r,0x20000000,pic,512,&job));
        for(unsigned i=8;i<end/4;++i){
            if(expected[i]==0x71000013)expected[i+4]|=0x88;
            if(expected[i]==0x71030009)expected[i+3]|=job.cabac_init<<24;
        }
        assert(!memcmp(expected,words,end));
    }
    uint8_t slice[scratch],frame[8192]{};
    if(argc>=3){
        Picture pic=argv[2][0]=='7'?Picture{1280,720,0}:Picture{1920,1088,0};
        const uint8_t prefix[]={0,0,0,1,0x67,66,0,42};
        const uint8_t hd[]={218,1,64,22,228},full[]={218,1,224,8,159,149};
        const uint8_t coded[]={218,1,224,8,153};
        bool uncropped=argv[2][0]=='1' && argv[2][3]=='8';
        const uint8_t pps[]={0,0,0,1,0x68,0xce,0x3c,0x80};
        bool write=argv[1][0]=='w';
        if(write){
            fwrite(prefix,1,sizeof(prefix),stdout);
            if(pic.w==1280)fwrite(hd,1,sizeof(hd),stdout);
            else if(uncropped)fwrite(coded,1,sizeof(coded),stdout);
            else fwrite(full,1,sizeof(full),stdout);
            fwrite(pps,1,sizeof(pps),stdout);
        }
        for(;pic.frame<4;++pic.frame){
            unsigned len=compressed(slice,pic);
            assert(len&&len<=scratch);
            regs[GPU_RING_HEAD/4]=r.tail;
            assert(emit(r,0x20000000,pic,len));
            if(write){fwrite(pps,1,4,stdout);fwrite(slice,1,len,stdout);}
            else{
                static uint8_t tiled[surface];
                unsigned height=uncropped?1088:pic.h==1088?1080:720;
                for(unsigned y=0;y<height*3/2;++y){
                    unsigned row=y<height?y:pic.uv()+y-height;
                    for(unsigned x=0;x<pic.w;++x){
                        int v=getchar();assert(v==(y<height?129:128));
                        tiled[row/32*pic.pitch()*32+x/128*4096+x%128/16*512+row%32*16+x%16]=v;
                    }
                }
                if(height==pic.h){
                    assert(!check_picture(tiled,pic));
                    tiled[0]=0;tiled[pic.pitch()*pic.uv()]=0;
                    assert(check_picture(tiled,pic)==2);
                }
            }
        }
        if(!write)assert(getchar()==EOF);
        return 0;
    }
    fixture(slice);
    if(argc==1){
        const uint8_t headers[]={0,0,0,1,0x67,66,0,10,0xda,0x79,
            0,0,0,1,0x68,0xce,0x3c,0x80,0,0,0,1};
        fwrite(headers,1,sizeof(headers),stdout);fwrite(slice,1,390,stdout);
    }else{
        assert(fread(frame,1,256,stdin)==256);
        assert(fread(frame+page,1,128,stdin)==128 && getchar()==EOF);
        assert(!check(frame));
        frame[0]^=1;frame[page+127]^=1;assert(check(frame)==2);
        puts("PASS AVC packet layout and software NV12 reference");
    }
}
