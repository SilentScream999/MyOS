#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "user/browser/webcore/MediaDecode.h"

uint64_t video_clock_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000ull+t.tv_nsec/1000000;}
void video_overlap(void){}
long doom_call(unsigned long n,unsigned long a,unsigned long b,unsigned long c,unsigned long d,unsigned long e){
    (void)n;(void)a;(void)b;(void)c;(void)d;(void)e;return -1;
}
static unsigned char* file(const char* path,unsigned* length){
    FILE* f=fopen(path,"rb");assert(f);assert(!fseek(f,0,SEEK_END));long size=ftell(f);assert(size>0&&size<64*1024*1024);
    assert(!fseek(f,0,SEEK_SET));unsigned char* bytes=malloc(size);assert(bytes&&fread(bytes,1,size,f)==(size_t)size);fclose(f);*length=size;return bytes;
}
int main(int argc,char** argv){
    assert(argc==3);unsigned length;unsigned char* bytes=file(argv[1],&length);int video=atoi(argv[2]);
    BrowserAVInfo info;BrowserAV* decoder=browser_av_open(bytes,length,3,&info);assert(decoder);
    assert(info.duration>=1500&&info.duration<3000&&info.channels>=1&&info.channels<=2&&info.rate>=8000&&info.rate<=48000);
    assert((info.width>0)==video);unsigned pictures=0,sound=0;double energy=0;MediaFrame f;
    for(unsigned count=0;;++count){
        assert(count<1000);int kind=browser_av_step(decoder,&f);assert(kind>=0);if(!kind)break;
        if(kind==1){assert(f.width==160&&f.height==90&&f.planes[0]&&f.planes[1]&&f.planes[2]);++pictures;}
        else {assert(kind==2&&f.samples>0&&f.samples<=8192&&f.audio[0]&&f.audio[1]);++sound;
            for(int i=0;i<f.samples;++i){assert(isfinite(f.audio[0][i]));energy+=fabs(f.audio[0][i]);}}
    }
    assert(sound>10&&energy>10);if(video)assert(pictures>=25);
    assert(!browser_av_seek(decoder,700));assert(browser_av_step(decoder,&f)>0);
    if(!video)assert(f.ms>=0&&f.ms<1000);
    assert(browser_av_seek(decoder,-1)<0);browser_av_close(decoder);
    for(unsigned count=0;count<12;++count)assert(!browser_av_open(bytes,count,3,&info));
    assert(!browser_av_open(bytes,length,0,&info));
    // Truncated PCM chunks and unsupported sample formats must be refused.
    if(!memcmp(bytes,"RIFF",4)){
        assert(!browser_av_open(bytes,length-1,3,&info));
        unsigned char saved=bytes[34];bytes[34]=24;assert(!browser_av_open(bytes,length,3,&info));bytes[34]=saved;
    }
    free(bytes);puts("PASS: browser media metadata, finite decoded PCM, video frames, seek, EOF and malformed input");
}
