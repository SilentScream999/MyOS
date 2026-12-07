// Exercise the actual player loop against a deterministic DMA clock. Video
// decode/storage spikes must not starve audio or evict future pictures.
#include <cassert>
#include <cstdio>
#define VIDEO_PLAYER_TEST
#include "user/video/player.cpp"
struct Media{unsigned kind,index;};
static Media picture{1,0},sound{2,0};
static uint64_t now_ms,queued_bytes,played_bytes,underflows;
static bool output_open,output_paused;
static uint32_t canvas[800*520];
static uint8_t yplane[1280*720],uvplane[640*360];
static float samples[1024];
static uint64_t disk_at,disk_reads,max_disk_read;
static void advance(unsigned ms){
    if(output_open&&!output_paused){uint64_t n=ms*192;if(n>queued_bytes){if(!audio_eof)++underflows;n=queued_bytes;}
        queued_bytes-=n;played_bytes+=n;}
    now_ms+=ms;
}
extern "C" long doom_call(unsigned long n,unsigned long a,unsigned long b,unsigned long c,unsigned long,unsigned long){
    if(n==231){auto*i=(GameInput*)b;*i={};i->tick_ms=now_ms;return 0;}
    if(n==205)return 0;
    if(n==222){advance(5);return 0;}
    if(n==138)return 0;
    if(n==8){disk_at=b;return disk_at;}
    if(n==0){++disk_reads;if(c>max_disk_read)max_disk_read=c;
        unsigned amount=c>4096?4096:c;for(unsigned i=0;i<amount;++i)((uint8_t*)b)[i]=(uint8_t)((disk_at+i)*17+3);
        disk_at+=amount;return amount;}
    if(n==35){advance(a);return 0;}
    if(n==224){switch(a){
        case 7:output_open=true;output_paused=false;queued_bytes=played_bytes=0;return 48000;
        case 10:output_open=false;queued_bytes=0;return 0;
        case 13:{uint64_t take=65536-queued_bytes;if(take>c)take=c;queued_bytes+=take;return take;}
        case 14:output_paused=b;return 0;
        case 15:return queued_bytes;
        case 16:return played_bytes;
        case 17:return 0;
    }}
    assert(!"unexpected syscall");return -1;
}
extern "C" Media*media_open(void*,MediaRead,MediaSeek,MediaCancel){return nullptr;}
extern "C" Media*media_open_tracks(void*,MediaRead,MediaSeek,MediaCancel,unsigned){return nullptr;}
extern "C" void media_close(Media*){}
extern "C" int media_has_audio(Media*){return 1;}
extern "C" int64_t media_duration(Media*){return 8000;}
extern "C" int media_seek(Media*,int64_t){return 0;}
extern "C" void media_skip_nonref(Media*,int){}
extern "C" const char*media_error(){return "mock decoder error";}
extern "C" int media_step(Media*m,MediaFrame*f){
    *f={};
    if(m->kind==2){advance(1);if(m->index==375)return 0;
        f->ms=(uint64_t)m->index++*1024*1000/48000;f->samples=1024;f->rate=48000;f->channels=2;f->audio[0]=f->audio[1]=samples;return 2;}
    if(m->index==480)return 0;
    advance(m->index&&m->index%60==0?100:8);
    f->ms=(uint64_t)m->index++*1000/60;f->width=1280;f->height=720;
    f->planes[0]=yplane;f->planes[1]=f->planes[2]=uvplane;f->stride[0]=1280;f->stride[1]=f->stride[2]=640;return 1;
}
int main(){
    window=1;surface={canvas,800,520};media=&picture;audio_media=&sound;duration=8000;audio_eof=false;
    uint64_t rendered=0;
    for(unsigned i=0;!ended&&i<10000;++i){
        tick();if(dirty&&now_ms-rendered>=16){render();rendered=now_ms;}
        assert(count<=8);advance(2);
    }
    assert(ended);assert(!underflows&&!video_audio_starvations);
    assert(video_frames_decoded==480&&video_frames_presented>350);
    assert(display_width==1280&&display_height==720); // Never reduce queued source to an 800x450 thumbnail.
    assert(video_max_present_gap_ms<150);
    printf("PASS: 720p60 schedule with 100 ms decode stalls: %llu displayed, %llu late drops, max gap %llu ms, zero audio starvation\n",
        (unsigned long long)video_frames_presented,(unsigned long long)video_frames_dropped,(unsigned long long)video_max_present_gap_ms);
    Media empty_video{1,0},empty_audio{2,375};media=&empty_video;audio_media=&empty_audio;
    reset_playback();position=clock_base=seek_target=0;
    for(unsigned i=0;!ended&&i<10000;++i){tick();advance(2);}
    assert(ended&&!stream&&empty_video.index==480);
    puts("PASS: a declared but empty audio track falls back to the video clock");
    // Two logical demux cursors share blocks, not a mutable file position.
    // Short underlying reads are filled; a cached overlapping read does no IO.
    started=false;fd=5;file_size=1024*1024;read_serial=0;
    for(auto&b:read_blocks){b.base=-1;b.used=0;}
    MediaCursor first{},second{};static uint8_t data[32768];
    assert(seek_media(&first,1000,0)==1000&&read_media(&first,data,16384)==16384);
    for(unsigned i=0;i<16384;++i)assert(data[i]==(uint8_t)((1000+i)*17+3));
    uint64_t reads=disk_reads;
    assert(seek_media(&second,2000,0)==2000&&read_media(&second,data,16384)==16384&&disk_reads==reads);
    for(unsigned i=0;i<16384;++i)assert(data[i]==(uint8_t)((2000+i)*17+3));
    assert(seek_media(&first,120000,0)==120000&&read_media(&first,data,32768)==32768);
    for(unsigned i=0;i<32768;++i)assert(data[i]==(uint8_t)((120000+i)*17+3));
    assert(seek_media(&first,-1,0)<0&&seek_media(&first,INT64_MAX,2)<0);
    assert(seek_media(&first,-10,2)==file_size-10&&read_media(&first,data,50)==10&&read_media(&first,data,1)==-541478725);
    assert(max_disk_read<=16384);
    puts("PASS: shared independent-cursor read cache, cross-block and short reads, EOF/seek bounds, 16 KiB kernel IO cap");
}
