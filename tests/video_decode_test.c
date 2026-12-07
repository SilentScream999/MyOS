#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#include "user/video/media.h"
typedef struct Input{FILE*f;int64_t size;int cancel;}Input;
uint64_t video_clock_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return(uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
long doom_call(unsigned long a,unsigned long b,unsigned long c,unsigned long d,unsigned long e,unsigned long f){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;abort();}
static int read_input(void*opaque,uint8_t*data,int size){Input*i=opaque;size_t n=fread(data,1,size,i->f);return n?(int)n:-541478725;}
static int64_t seek_input(void*opaque,int64_t off,int whence){Input*i=opaque;if(whence==0x10000)return i->size;
    if(fseek(i->f,off,whence&~0x20000))return -1;return ftell(i->f);}
static int cancel(void*opaque){return((Input*)opaque)->cancel;}
int main(int argc,char**argv){
    assert(argc>=3);Input in={fopen(argv[1],"rb"),0,0};assert(in.f);fseek(in.f,0,SEEK_END);in.size=ftell(in.f);rewind(in.f);
    Media*m=media_open(&in,read_input,seek_input,cancel);
    if(!strcmp(argv[2],"reject")){if(m)media_close(m);fclose(in.f);puts("PASS: rejected/did not crash on malformed or unsupported input");return m?1:0;}
    assert(m);assert(media_duration(m)>0);int video=0,audio=0;int64_t last=-1000000;double energy=0;
    FILE*raw=argc>3?fopen(argv[3],"wb"):NULL;
    for(unsigned n=0;;++n){assert(n<10000);MediaFrame f;int r=media_step(m,&f);if(r<0){fprintf(stderr,"%s\n",media_error());abort();}if(!r)break;
        if(r==1){assert(f.ms>=last);last=f.ms;++video;
            if(raw)for(int p=0;p<3;++p){int w=(f.width+(p?1:0))>>(p?1:0),h=(f.height+(p?1:0))>>(p?1:0);
                for(int y=0;y<h;++y)assert(fwrite(f.planes[p]+y*f.stride[p],1,w,raw)==(size_t)w);}}
        else {assert(f.rate>=8000&&f.rate<=48000);audio+=f.samples;
            for(int i=0;i<f.samples;++i){assert(f.audio[0][i]==f.audio[0][i]);energy+=(double)f.audio[0][i]*f.audio[0][i];}}
    }
    if(raw)fclose(raw);assert(video>=30);if(media_has_audio(m))assert(audio>10000&&energy>1);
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
