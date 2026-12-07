#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#include "user/video/media.h"
#include "src/core/avc.h"
typedef struct Input{FILE*f;int64_t size;int cancel;}Input;
uint64_t video_clock_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return(uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static FILE*reference;
static int mode,calls,overlaps,inflight,releases;
static WyzAvc pending;
void video_overlap(void){assert(inflight==1);inflight=2;++overlaps;}
long doom_call(unsigned long a,unsigned long b,unsigned long c,unsigned long d,unsigned long e,unsigned long f){
    if(a==35){assert(b==1&&inflight==2);return 0;}
    assert(a==234);
    if(!b&&c==2)return reference&&mode>=7?WYZ_AVC_SURFACES:-1;
    if(c==sizeof(WyzAvcSurface)){
        WyzAvcSurface* op=(WyzAvcSurface*)b;
        assert(op->ticket>=3&&op->ticket<=calls);
        if(!op->pixels){++releases;return 0;}
        assert(!fseek(reference,(op->ticket-1)*op->capacity,SEEK_SET));
        assert(fread((void*)op->pixels,1,op->capacity,reference)==op->capacity);
        return 0;
    }
    if(!b)return reference&&(!c||mode!=1)?1:-1;
    if(c==sizeof(WyzAvcBegin)){
        assert(!inflight);
        pending=((WyzAvcBegin*)b)->job;inflight=1;
        return calls+1;
    }
    WyzAvc*j=(WyzAvc*)b;
    if(c==sizeof(WyzAvcCollect)){
        WyzAvcCollect* result=(WyzAvcCollect*)b;
        assert(inflight==2&&result->ticket==calls+1&&result->pixels==pending.pixels);
        if(mode==6&&d&&media_gpu_timing().wait_sleeps<2*(calls+1))return WYZ_AVC_PENDING;
        if(mode==2&&calls==9&&d)return WYZ_AVC_PENDING;
        inflight=0;j=&pending;
    }else assert(c==sizeof(*j)&&mode==1);
    assert(j->width<=1920&&j->height<=1088);
    assert(j->bits>=8&&j->bits<j->length*8&&j->length<=WYZ_AVC_MAX);
    assert(j->predicted?j->previous==(unsigned)calls:!j->previous);
    if(mode==5||mode==6)assert(j->cabac&&j->transform8==(mode==6)&&!(j->bits&7)&&j->cabac_init<=2);
    ++calls;
    if((mode==2||mode==8)&&calls==10)return -5;
    if(mode>=7&&calls>2){assert(!j->pixels);return calls;}
    unsigned bytes=j->width*j->height*3/2;
    assert(fread((void*)j->pixels,1,bytes,reference)==bytes);
    if(mode==3&&calls==2)((uint8_t*)j->pixels)[0]^=1;
    return calls;
}
static int read_input(void*opaque,uint8_t*data,int size){Input*i=opaque;size_t n=fread(data,1,size,i->f);return n?(int)n:-541478725;}
static int64_t seek_input(void*opaque,int64_t off,int whence){Input*i=opaque;if(whence==0x10000)return i->size;
    if(fseek(i->f,off,whence&~0x20000))return -1;return ftell(i->f);}
static int cancel(void*opaque){return((Input*)opaque)->cancel;}
int main(int argc,char**argv){
    assert(argc>=3);Input in={fopen(argv[1],"rb"),0,0};assert(in.f);fseek(in.f,0,SEEK_END);in.size=ftell(in.f);rewind(in.f);
    if(argc==6){reference=fopen(argv[4],"rb");assert(reference);mode=atoi(argv[5]);}
    Media*m=media_open(&in,read_input,seek_input,cancel);
    if(!strcmp(argv[2],"reject")){if(m)media_close(m);fclose(in.f);puts("PASS: rejected/did not crash on malformed or unsupported input");return m?1:0;}
    assert(m);assert(media_duration(m)>0);int video=0,audio=0;int64_t last=-1000000;double energy=0;
    FILE*raw=argc>3?fopen(argv[3],"wb"):NULL;
    for(unsigned n=0;;++n){assert(n<10000);if(mode==4&&calls>=5&&calls<=9)
            media_report_lag(m,calls==6?0:130);
        MediaFrame f;int r=media_step(m,&f);if(r<0){fprintf(stderr,"%s\n",media_error());abort();}if(!r)break;
        if(r==1){assert(f.ms>=last);last=f.ms;++video;
            if(f.surface){
                assert(mode>=7&&f.token==video);
                if(mode==9)continue; // retain only the handle on the steady-state path
                static uint8_t pixels[1920*1080*3/2];
                assert(!media_surface_copy(f.surface,pixels,f.width,f.height));
                assert(fwrite(pixels,1,f.width*f.height*3/2,raw)==f.width*f.height*3/2);
            }else if(raw)for(int p=0;p<3;++p){int w=(f.width+(p?1:0))>>(p?1:0),h=(f.height+(p?1:0))>>(p?1:0);
                for(int y=0;y<h;++y)assert(fwrite(f.planes[p]+y*f.stride[p],1,w,raw)==(size_t)w);}}
        else {assert(f.rate>=8000&&f.rate<=48000);audio+=f.samples;
            for(int i=0;i<f.samples;++i){assert(f.audio[0][i]==f.audio[0][i]);energy+=(double)f.audio[0][i]*f.audio[0][i];}}
    }
    if(raw)fclose(raw);assert(video>=30);if(media_has_audio(m))assert(audio>10000&&energy>1);
    if(reference){
        unsigned used,mask;int failure;media_gpu_stats(m,&used,&mask,&failure);
        printf("mode %d submissions %d hardware %u verified %u fallback %d\n",mode,calls,used,mask,failure);
        fflush(stdout);
        assert(!inflight&&overlaps==(mode==1?0:calls));
        assert(media_gpu_timing().split_jobs==overlaps);
        if(mode==1||(mode>=5&&mode<=7))assert(used==video-2&&mask==3&&!failure);
        if(mode==6)assert(media_gpu_timing().wait_sleeps==2*calls);
        if(mode==2)assert(media_gpu_timing().wait_sleeps==16);
        if(mode==7)assert(media_gpu_timing().direct==video-2);
        if(mode==8)assert(media_gpu_timing().direct==7&&media_gpu_timing().readbacks==8);
        if(mode==2||mode==8)assert(used==7&&failure==-5);
        if(mode==4)assert(calls==9&&used==7&&mask==3&&failure==-10);
        if(mode==3)assert(!used&&failure==-7);
        if(mode==9)assert(media_gpu_timing().direct==video-2&&!media_gpu_timing().readbacks&&!failure);
        media_close(m);
        if(mode>=7)assert(releases==media_gpu_timing().direct);
        fclose(reference);reference=NULL;fclose(in.f);return 0;
    }
    assert(!media_seek(m,1000));int found=0;
    for(unsigned i=0;i<500&&!found;++i){MediaFrame f;int r=media_step(m,&f);assert(r>=0);if(!r)break;if(r==1&&f.ms>=1000)found=1;}
    assert(found);media_close(m);fclose(in.f);printf("PASS: %d ordered video frames, %d audio samples, nonzero PCM, keyframe seek\n",video,audio);
    // Separate cursors must expose only their selected track. Audio reaches its
    // next packet without decoding intervening video or filling a picture queue.
    for(unsigned mask=1;mask<=2;++mask){
        in.f=fopen(argv[1],"rb");assert(in.f);m=media_open_tracks(&in,read_input,seek_input,cancel,mask);assert(m);
        unsigned frames=0;for(unsigned n=0;;++n){assert(n<10000);MediaFrame f;int r=media_step(m,&f);assert(r>=0);if(!r)break;assert(r==(int)mask);++frames;}
        assert(mask==2&&!audio?frames==0:frames>0);
        if(frames){assert(!media_seek(m,1000));MediaFrame f;assert(media_step(m,&f)==(int)mask);}
        media_close(m);fclose(in.f);
    }
    puts("PASS: independent track selection, drain and keyframe seek");
}
