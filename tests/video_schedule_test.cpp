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
static uint8_t yplane[1920*1080],uvplane[960*540];
static bool usb,fast60;
static int color_result;
static unsigned late_run;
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
    if(n==235){
        assert(a==window);
        if(!b)return c==2?color_result!=-2:c?color_queued:1;
        auto& req=*(VideoPresent*)b;
        assert(req.valid());
        if(c==sizeof(VideoPresentControls)){
            auto& ui=*(VideoPresentControls*)b;
            assert(ui.valid()&&ui.source.token==42&&!req.pixels);
            assert(ui.count==(fullscreen?2u:0u)+(paused||ended||!media));
            return color_result;
        }
        if(current_yuv->token){
            assert(c==sizeof(VideoPresentSurface)&&!req.pixels);
            assert(((VideoPresentSurface*)b)->token==42);
        }else assert(c==sizeof(req)&&req.pixels==(uintptr_t)current_yuv->pixels);
        assert(req.w==640&&req.h==360&&req.x==80&&req.y==56&&req.matrix==2);
        return color_result;
    }
    if(n==222){advance(fast60?3:5);return 0;}
    if(n==138)return 0;
    if(n==8){disk_at=b;return disk_at;}
    if(n==0){++disk_reads;if(c>max_disk_read)max_disk_read=c;
        // The report measures a whole 64 KiB miss, split into four reads.
        if(fast60)advance(1);
        else if(usb)advance((disk_at/65536)%10==4?(disk_at%65536==0?27:28):4);
        unsigned amount=!usb&&c>4096?4096:c;for(unsigned i=0;i<amount;++i)((uint8_t*)b)[i]=(uint8_t)((disk_at+i)*17+3);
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
static int held,readbacks;
extern "C" void* media_surface_hold(void* p){assert(p==&held);++held;return p;}
extern "C" void media_surface_drop(void* p){assert(p==&held&&held==1);--held;}
extern "C" int media_surface_copy(void* p,uint8_t* pixels,unsigned w,unsigned h){
    assert(p==&held&&held==1);++readbacks;memset(pixels,128,w*h*3/2);return 0;
}
extern "C" void media_close(Media*){}
extern "C" int media_has_audio(Media*){return 1;}
extern "C" int64_t media_duration(Media*){return 8000;}
extern "C" int media_seek(Media*,int64_t){return 0;}
extern "C" void media_report_lag(Media*,int64_t lag){
    if(usb){late_run=lag>100?late_run+1:0;assert(late_run<3);}
}
extern "C" void media_skip_nonref(Media*,int){}
extern "C" const char*media_error(){return "mock decoder error";}
extern "C" int media_step(Media*m,MediaFrame*f){
    *f={};
    if(usb){
        auto&cursor=m->kind==2?audio_cursor:video_cursor;
        unsigned total=m->kind==2?(fast60?1500:375):(fast60?1920:240);
        if(m->index==total)return 0;
        int64_t end=file_size*(m->index+1)/total;
        uint8_t buf[32768];
        while(cursor.at<end){
            int64_t at=cursor.at;
            int n=read_media(&cursor,buf,end-at);
            assert(n>0&&buf[0]==(uint8_t)(at*17+3));
        }
        if(m->kind==1){
            if(fast60){
                uint64_t posted=now_ms,converted=prepared_frames;
                video_overlap();
                if(converted!=prepared_frames)advance(4);
                // Stress every picture at the E470's previous 12 ms peak,
                // including a 2 ms synchronous tail for collection.
                if(now_ms-posted<10)advance(10-(now_ms-posted));
                advance(2); // collect and read back
            }else advance(14);
            f->ms=(uint64_t)m->index++*1000/(fast60?60:30);
            f->width=1920;f->height=1080;f->stride[0]=1920;f->stride[1]=f->stride[2]=960;
            f->planes[0]=yplane;f->planes[1]=f->planes[2]=uvplane;return 1;
        }
    }
    if(m->kind==2){advance(1);if(m->index==(fast60?1500:375))return 0;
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
    assert(ensure_read_cache());
    for(unsigned i=0;i<cache_blocks;++i){auto& b=read_blocks[i];b.base=-1;b.used=0;}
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
    for(int pass=0;pass<3;++pass){
        fast60=pass==2;duration=fast60?32000:8000;
        usb=true;file_size=fast60?25000013:pass?9400013:7014340;
        startup_bytes=video_max_read_ms=video_frames_published=0;load_begin=now_ms;
        video_cursor=audio_cursor={};prefetched_bytes=0;disk_reads=video_read_bytes=video_max_av_lag_ms=0;
        for(unsigned i=0;i<cache_blocks;++i)read_blocks[i].base=-1;
        picture.index=sound.index=0;media=&picture;audio_media=&sound;
        reset_playback();position=clock_base=seek_target=0;
        video_frames_decoded=video_frames_presented=video_frames_dropped=0;
        video_max_present_gap_ms=0;
        for(unsigned i=0;!ended&&i<50000;++i){
            uint64_t before=now_ms,bytes_before=video_read_bytes;
            tick();if(render_due())render();
            if(!ended)advance(playback_delay(before,bytes_before));
        }
        printf("startup %llu ms, %llu bytes, published %llu\n",(unsigned long long)startup_ms,
            (unsigned long long)startup_bytes,(unsigned long long)video_frames_published);
        printf("USB: %llu bytes, %llu frames, %llu ms max lag, %llu ms max gap, %lld ms clock\n",
            (unsigned long long)video_read_bytes,(unsigned long long)video_frames_presented,
            (unsigned long long)video_max_av_lag_ms,(unsigned long long)video_max_present_gap_ms,(long long)position);
        assert(ended&&video_frames_decoded==(fast60?1920:240));
        assert(startup_bytes<file_size&&startup_bytes<=5*1024*1024);
        if(fast60)printf("Prepared %llu, published during decode %llu\n",
            (unsigned long long)prepared_frames,(unsigned long long)overlap_publishes);
        if(fast60){
            // Some deadlines fall between jobs. Require most publications
            // inside the split interval and every picture on the timeline.
            assert(prepared_frames>1800&&overlap_publishes>video_frames_published/2);
            assert(video_frames_published==1920&&video_max_present_gap_ms<35&&startup_bytes<2*1024*1024);
        }
        else if(!pass)assert(video_frames_presented==240&&video_max_present_gap_ms<50);
        else assert(video_frames_presented==240&&video_max_present_gap_ms<70);
        assert(video_read_bytes==file_size&&prefetched_bytes>0&&max_disk_read<=16384);
        assert(!underflows&&!video_audio_starvations&&position<duration+200&&video_max_av_lag_ms<100);
    }
    reset_playback();count=1;frames[0].ms=100;
    auto* visible=displayed;video_overlap();
    assert(prepared==frames&&displayed==visible);
    reset_playback();assert(!prepared&&displayed==visible);
    gpu_color=true;picture.index=0;media=&picture;
    assert(ensure_picture_storage(1920,1080));
    frames[0].w=1920;frames[0].h=1080;frames[0].bt709=1;frames[0].full_range=0;
    show_frame(frames[0]);render();
    assert(!dirty&&color_queued==1&&!rgba_valid);
    color_result=-2;render();assert(dirty&&gpu_color&&color_busy==1);
    started=true;published_pts=-1;assert(!render_due());
    advance(2);assert(!render_due()&&color_busy==1);
    color_result=-1;advance(2);assert(render_due());render();assert(!dirty&&!gpu_color&&rgba_valid);
    MediaFrame direct{};
    direct.width=1920;direct.height=1080;direct.bt709=1;direct.surface=&held;direct.token=42;
    color_result=0;gpu_color=true;
    convert(frames[1],direct);show_frame(frames[1]);render();
    assert(direct_queued==1&&held==1&&!readbacks&&!rgba_valid);
    fullscreen=controls_visible=true;interaction_at=now_ms;
    render();
    // This panel crosses the lower letterbox edge. Its upper corner must
    // expose video, its antialiased pixels must carry partial coverage, and
    // controls outside the image must remain opaque on the window canvas.
    auto panel=VideoLayout(surface.w,surface.h,true).panel;
    assert(canvas[panel.y*800+panel.x]==0);
    bool partial=false;
    for(int y=0;y<10;++y)for(int x=0;x<10;++x){
        unsigned alpha=canvas[(panel.y+y)*800+panel.x+x]>>24;
        partial|=alpha>0&&alpha<255;
    }
    assert(partial&&canvas[(panel.y+98)*800+panel.x+40]==0xff171923);
    paused=true;render();paused=false;ended=true;render();
    assert(overlay_queued==3&&!readbacks&&!rgba_valid);
    reset_playback(true);assert(held==1&&head==2&&!readbacks);
    media=nullptr;render();assert(overlay_queued==4&&!readbacks);
    color_result=-1;render();assert(!gpu_color&&rgba_valid&&readbacks==1);
    assert(canvas[(panel.y+3)*800+panel.x+40]==0xff171923);
    reset_playback();assert(!held&&readbacks==1);
    puts("PASS: direct surface publication, lazy readback and release");
    puts("PASS: planar GPU publication, busy retry and immediate CPU fallback");
    puts("PASS: shared independent-cursor read cache, cross-block and short reads, EOF/seek bounds, 16 KiB kernel IO cap");
}
