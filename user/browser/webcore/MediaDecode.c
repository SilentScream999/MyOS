#include "MediaDecode.h"
#include <stdlib.h>
#include <string.h>
#include <libavutil/error.h>
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#include "third_party/minimp3/minimp3.h"

struct BrowserAV {
    const unsigned char* bytes;
    unsigned length,cursor,start,end,rate,channels,kind;
    int64_t samples,total,skip;
    Media* mp4;
    mp3dec_t mp3;
    int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    float audio[2][1152];
};
static unsigned le16(const unsigned char* p){return p[0]|(unsigned)p[1]<<8;}
static unsigned le32(const unsigned char* p){return le16(p)|(unsigned)le16(p+2)<<16;}
static int read_bytes(void* p,uint8_t* out,int count){
    BrowserAV* a=p;
    if(count<0)return AVERROR(EINVAL);
    if(a->cursor==a->length)return AVERROR_EOF;
    if((unsigned)count>a->length-a->cursor)count=a->length-a->cursor;
    memcpy(out,a->bytes+a->cursor,count);a->cursor+=count;return count;
}
static int64_t seek_bytes(void* p,int64_t offset,int whence){
    BrowserAV* a=p;
    if(whence==0x10000)return a->length;
    if(whence<0||whence>2)return -1;
    int64_t base=whence==0?0:whence==1?a->cursor:a->length;
    if(offset < -base || offset > (int64_t)a->length-base)return -1;
    a->cursor=base+offset;return a->cursor;
}
static int cancelled(void* p){(void)p;return 0;}
static unsigned mp3_frame(const BrowserAV* a,unsigned at){
    if(at>a->end||a->end-at<4)return 0;
    const uint8_t* h=a->bytes+at;
    if(!hdr_valid(h)||HDR_GET_LAYER(h)!=1||hdr_sample_rate_hz(h)!=a->rate
        ||(HDR_IS_MONO(h)?1u:2u)!=a->channels)return 0;
    int count=hdr_frame_bytes(h,0)+hdr_padding(h);
    return count>=4&&(unsigned)count<=a->end-at?(unsigned)count:0;
}
static int open_mp3(BrowserAV* a){
    unsigned at=0;
    if(a->length>=10&&!memcmp(a->bytes,"ID3",3)){
        const uint8_t* p=a->bytes;
        if((p[6]|p[7]|p[8]|p[9])&128)return 0;
        unsigned tag=10+((unsigned)p[6]<<21)+((unsigned)p[7]<<14)+((unsigned)p[8]<<7)+p[9];
        if(p[5]&16)tag+=10;
        if(tag>a->length)return 0;at=tag;
    }
    a->end=a->length;
    if(a->end>=128&&!memcmp(a->bytes+a->end-128,"TAG",3))a->end-=128;
    if(a->end<at||a->end-at<4||!hdr_valid(a->bytes+at)||HDR_GET_LAYER((a->bytes+at))!=1)return 0;
    a->rate=hdr_sample_rate_hz(a->bytes+at);a->channels=HDR_IS_MONO((a->bytes+at))?1:2;
    if(a->rate<8000||a->rate>48000)return 0;
    a->start=a->cursor=at;
    while(at<a->end){
        unsigned count=mp3_frame(a,at);if(!count)return 0;
        a->total+=hdr_frame_samples(a->bytes+at);at+=count;
        if(a->total>(int64_t)a->rate*7200)return 0;
    }
    if(!a->total)return 0;
    mp3dec_init(&a->mp3);a->kind=2;return 1;
}
static int open_wave(BrowserAV* a){
    if(a->length<12||memcmp(a->bytes,"RIFF",4)||memcmp(a->bytes+8,"WAVE",4))return 0;
    unsigned riff=le32(a->bytes+4);if(riff<4||riff>a->length-8)return 0;
    unsigned end=riff+8;int format=0,haveData=0;
    for(unsigned at=12;at<=end&&end-at>=8;){
        const uint8_t* p=a->bytes+at;unsigned count=le32(p+4);at+=8;
        if(count>end-at)return 0;
        if(!memcmp(p,"fmt ",4)){
            if(count<16||le16(p+8)!=1||le16(p+22)!=16)return 0;
            a->channels=le16(p+10);a->rate=le32(p+12);
            if(a->channels<1||a->channels>2||a->rate<8000||a->rate>48000
                ||le16(p+20)!=a->channels*2||le32(p+16)!=a->rate*a->channels*2)return 0;
            format=1;
        }else if(!memcmp(p,"data",4)&&!haveData){a->start=at;a->end=at+count;haveData=1;}
        at+=count;if(count&1){if(at==end)return 0;++at;}
    }
    if(!format||!haveData||(a->end-a->start)%(a->channels*2))return 0;
    a->total=(a->end-a->start)/(a->channels*2);a->cursor=a->start;a->kind=3;return a->total>0;
}
BrowserAV* browser_av_open(const unsigned char* bytes,unsigned length,unsigned tracks,BrowserAVInfo* info){
    if(!bytes||!info||!tracks||(tracks&~3u)||length<4||length>64*1024*1024)return NULL;
    BrowserAV* a=calloc(1,sizeof(*a));if(!a)return NULL;
    a->bytes=bytes;a->length=length;*info=(BrowserAVInfo){0};
    if(open_wave(a)||open_mp3(a)){
        info->rate=a->rate;info->channels=a->channels;info->duration=a->total*1000/a->rate;return a;
    }
    a->cursor=0;a->mp4=media_open_tracks(a,read_bytes,seek_bytes,cancelled,tracks|4);
    if(!a->mp4){browser_av_close(a);return NULL;}
    a->kind=1;media_video_size(a->mp4,&info->width,&info->height);
    media_audio_format(a->mp4,&info->rate,&info->channels);info->duration=media_duration(a->mp4);
    if(info->duration<=0||info->duration>7200000){browser_av_close(a);return NULL;}
    return a;
}
void browser_av_close(BrowserAV* a){if(a){media_close(a->mp4);free(a);}}
int browser_av_step(BrowserAV* a,MediaFrame* out){
    if(!a||!out)return -1;if(a->kind==1)return media_step(a->mp4,out);
    while(a->cursor<a->end){
        unsigned count;
        if(a->kind==2){
            mp3dec_frame_info_t f={0};unsigned bytes=mp3_frame(a,a->cursor);if(!bytes)return -1;
            count=mp3dec_decode_frame(&a->mp3,a->bytes+a->cursor,bytes,a->pcm,&f);
            a->cursor+=bytes;
            if(!count){a->samples+=hdr_frame_samples(a->bytes+a->cursor-bytes);continue;}
            if(count>1152||f.hz!=(int)a->rate||f.channels!=(int)a->channels)return -1;
        }else{
            count=(a->end-a->cursor)/(a->channels*2);if(count>1024)count=1024;
            for(unsigned i=0;i<count*a->channels;++i)a->pcm[i]=(int16_t)le16(a->bytes+a->cursor+i*2);
            a->cursor+=count*a->channels*2;
        }
        unsigned skip=a->skip>a->samples?(unsigned)(a->skip-a->samples):0;
        if(skip>=count){a->samples+=count;continue;}
        for(unsigned i=skip;i<count;++i)for(unsigned ch=0;ch<2;++ch)
            a->audio[ch][i-skip]=a->pcm[i*a->channels+(a->channels==1?0:ch)]/32768.f;
        *out=(MediaFrame){.ms=(a->samples+skip)*1000/a->rate,.rate=a->rate,.channels=a->channels,
            .samples=count-skip,.audio={a->audio[0],a->audio[1]}};
        a->samples+=count;return 2;
    }
    return 0;
}
int browser_av_seek(BrowserAV* a,int64_t ms){
    if(!a||ms<0||ms>7200000)return -1;if(a->kind==1)return media_seek(a->mp4,ms);
    int64_t sample=ms*a->rate/1000;if(sample>a->total)sample=a->total;
    a->skip=sample;
    if(a->kind==3){a->samples=sample;a->cursor=a->start+sample*a->channels*2;return 0;}
    a->samples=0;a->cursor=a->start;mp3dec_init(&a->mp3);
    int64_t warm=sample>40*1152?sample-40*1152:0;
    while(a->cursor<a->end){
        unsigned count=mp3_frame(a,a->cursor);if(!count)return -1;
        unsigned samples=hdr_frame_samples(a->bytes+a->cursor);
        if(a->samples+samples>warm)break;
        a->samples+=samples;a->cursor+=count;
    }
    return 0;
}
