// Native Video Player, GPL-2.0-or-later.
#define NATIVE_HOST_TEST
#define UI_PREMULTIPLIED_CANVAS
#include <stddef.h>
extern "C" void*memcpy(void*,const void*,size_t);
extern "C" void*memset(void*,int,size_t);
extern "C" void*malloc(size_t) noexcept;
extern "C" void*realloc(void*,size_t) noexcept;
#ifndef VIDEO_PLAYER_TEST
extern "C" int snprintf(char*,size_t,const char*,...);
#endif
#include "user/native_file_dialog.h"
#include "user/native_audio.h"
#include "user/audio_resampler.h"
#include "src/gui/game_input.h"
#include "media.h"
#include "src/core/video_present.h"
#include "pixels.h"
#include "view.h"
#include "user/native_controls.h"
extern "C" long doom_call(unsigned long,unsigned long=0,unsigned long=0,unsigned long=0,unsigned long=0,unsigned long=0);
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e){return doom_call(n,a,b,c,d,e);}
static uint64_t window;
static NativeSurface surface{};
static NativeFileDialog picker;
static bool exiting,dirty=true,paused,ended,stream,started,video_eof,audio_eof;
static bool muted;
static unsigned volume=100;
static char path[256],message[192]="Open an MP4 video to get started.";
static int64_t fd=-1,file_size,duration,position,seek_target,clock_base;
static uint64_t wall_base,paused_at,submitted;
static Media*media,*audio_media;
struct MediaCursor{int64_t at;};
static MediaCursor video_cursor{},audio_cursor{};
struct ReadBlock{int64_t base;unsigned size=0;uint64_t used=0;uint8_t data[65536];};
// Commit the read cache only when opening a clip.
static constexpr unsigned cache_blocks=128;
static uint64_t load_begin,startup_ms,startup_bytes;
static ReadBlock* read_blocks;
static bool ensure_read_cache(){
    if(read_blocks)return true;
    read_blocks=(ReadBlock*)malloc(sizeof(ReadBlock)*cache_blocks);
    if(!read_blocks)return false;
    for(unsigned i=0;i<cache_blocks;++i){read_blocks[i].base=-1;read_blocks[i].size=0;read_blocks[i].used=0;}
    return true;
}
static bool prefetch_failed;
static uint64_t prefetched_bytes;
static uint64_t read_serial;
static AudioResampler resampler;
static int16_t pcm[98320];
static unsigned pending,sent;
static const int max_source_w=1920,max_source_h=1080;
struct VideoFrame{int64_t ms;int w,h,full_range,bt709;void* surface;uint64_t token;mutable bool copied;mutable uint8_t* pixels;size_t capacity;};
// Eight future pictures plus the last displayed I420 picture for redraws.
static VideoFrame frames[9];
static const VideoFrame* current_yuv;
static bool gpu_color,rgba_valid;
static uint64_t color_base,color_queued,direct_queued,overlay_queued,color_busy,color_retry_at,color_blocked_since;
static int color_error;
static void ensure_rgba();
static unsigned head,count;
// Keep the visible image stable while preparing the next queued picture.
static uint32_t *displayed,*staging;
static size_t rgba_capacity;
// Allocate once per larger source, before playback uses the queue. Keep the
// same queue depth and double buffering, without maximum-size launch BSS.
static bool ensure_picture_storage(unsigned w,unsigned h){
    if(!w||!h||w>max_source_w||h>max_source_h)return false;
    size_t yuv=w*h+2*((w+1)/2)*((h+1)/2),rgb=w*h*4;
    for(auto& f:frames)if(f.capacity<yuv){
        auto* p=(uint8_t*)realloc(f.pixels,yuv);if(!p)return false;
        f.pixels=p;f.capacity=yuv;
    }
    if(rgba_capacity<rgb){
        auto* p=(uint32_t*)realloc(displayed,rgb);if(!p)return false;displayed=p;
        p=(uint32_t*)realloc(staging,rgb);if(!p)return false;staging=p;
        rgba_capacity=rgb;
    }
    return true;
}
static VideoFrame* prepared;
static uint64_t prepared_frames,overlap_publishes;
static int display_width,display_height;
static bool fullscreen,controls_visible=true,opening,has_error,resize_pending;
static uint64_t interaction_at,last_click_at;
static int hover=-1,last_click_x,last_click_y;
static bool seek_drag,volume_drag;
// Exported counters support emulator diagnostics without exposing implementation
// details in the application UI.
uint64_t video_frames_decoded,video_frames_presented,video_frames_dropped;
uint64_t video_audio_starvations,video_max_decode_ms,video_max_convert_ms,video_max_present_gap_ms,video_last_present_ms;
uint64_t video_max_render_ms,video_frames_published,video_max_publish_gap_ms,video_read_misses,video_read_hits,video_read_bytes,video_max_read_ms;
uint64_t video_max_av_lag_ms;
static int source_width,source_height,source_step_ms;
static int64_t source_previous_pts=-1,published_pts=-1;
static uint64_t published_at;
static uint64_t render_clock;
static bool audio_starved,picture_ready;
int64_t video_last_pts,video_clock_position;
extern "C" uint64_t video_clock_ms(){GameInput input{};native_call(231,window,(uint64_t)&input,sizeof(input));return input.tick_ms;}
static void poll();
static void render();
static void present();
static void accept_resize();
// A new picture is already paced by its media timestamp. Only throttle
// control-only redraws, otherwise render time is added to every frame period.
static bool render_due(){
    if(!dirty)return false;
    uint64_t now=video_clock_ms();
    if(color_retry_at&&gpu_color){
        if(now<color_retry_at)return false;
        if(now-color_blocked_since>=50){
            // A wedged or monopolized queue must not stall playback.
            gpu_color=false;color_error=-2;
        }else if((int64_t)native_call(235,window,0,2)==0){
            color_retry_at=now+2;return false;
        }
    }
    return (started&&published_pts!=video_last_pts)||now-render_clock>=16;
}
static void service_io(){
    poll();accept_resize();
    if(started&&!paused&&media&&!exiting){present();if(render_due())render();}
}
#ifndef VIDEO_PLAYER_TEST
#include "src/core/process_info.h"
struct CpuSample {uint64_t busy,elapsed;};
static CpuSample cpu_start,cpu_end;
static CpuSample sample_cpu(){
    static ProcessInfo info[256];
    ProcessTotals totals{};
    unsigned pid=native_call(39);
    int64_t n=native_call(218,(uint64_t)info,256,(uint64_t)&totals);
    for(int i=0;i<n&&i<256;++i)if(info[i].pid==pid)
        return {info[i].cpu_cycles,totals.elapsed_cycles};
    return {};
}
#endif
static void write_status(){
    MediaGpuTiming timing{};
    int cpu_permille=-1;
    int64_t completed=0;
    if(color_queued){
        int64_t total=native_call(235,window,0,1);
        completed=total>=(int64_t)color_base?total-color_base:-1;
    }
    unsigned gpu_used=0,gpu_verified=0;int gpu_failure=0;
#ifndef VIDEO_PLAYER_TEST
    if(!cpu_end.elapsed)cpu_end=sample_cpu();
    CpuSample end=cpu_end;
    if(cpu_start.elapsed&&end.elapsed>cpu_start.elapsed&&end.busy>=cpu_start.busy)
        cpu_permille=(end.busy-cpu_start.busy)*1000/(end.elapsed-cpu_start.elapsed);
    timing=media_gpu_timing();
    media_gpu_stats(media,&gpu_used,&gpu_verified,&gpu_failure);
#endif
    char text[1792];int n=snprintf(text,sizeof(text),
        "WyzarOS video continuity report\nfile=%s\nsource=%dx%d\nobserved_frame_step_ms=%d\nposition_ms=%lld\n"
        "decoded=%llu\nselected=%llu\npublished=%llu\nlate_drops=%llu\naudio_starvations=%llu\n"
        "max_decode_ms=%llu\nmax_convert_ms=%llu\nmax_render_ms=%llu\nmax_present_gap_ms=%llu\nmax_publish_gap_ms=%llu\nmax_av_lag_ms=%llu\n"
        "read_misses=%llu\nread_hits=%llu\nread_bytes=%llu\nmax_read_ms=%llu\nprefetch_bytes=%llu\nstartup_ms=%llu\nstartup_bytes=%llu\n"
        "vcs_frames=%u\nvcs_verified_mask=%u\nvcs_fallback=%d\nmax_vcs_submit_ms=%llu\n"
        "max_vcs_collect_ms=%llu\nvcs_split_jobs=%llu\nvcs_work_ms=%llu\nprepared_frames=%llu\noverlap_publishes=%llu\n"
        "vcs_wait_sleeps=%llu\nvcs_wait_ms=%llu\nplayer_cpu_permille=%d\n"
        "rcs_queued=%llu\nrcs_completed=%lld\nrcs_busy=%llu\nrcs_error=%d\nzero_copy_frames=%llu\nzero_copy_readbacks=%llu\nzero_copy_queued=%llu\nrcs_overlay_queued=%llu\n",
        path,source_width,source_height,source_step_ms,(long long)position,
        (unsigned long long)video_frames_decoded,(unsigned long long)video_frames_presented,(unsigned long long)video_frames_published,
        (unsigned long long)video_frames_dropped,(unsigned long long)video_audio_starvations,
        (unsigned long long)video_max_decode_ms,(unsigned long long)video_max_convert_ms,(unsigned long long)video_max_render_ms,
        (unsigned long long)video_max_present_gap_ms,(unsigned long long)video_max_publish_gap_ms,
        (unsigned long long)video_max_av_lag_ms,
        (unsigned long long)video_read_misses,(unsigned long long)video_read_hits,(unsigned long long)video_read_bytes,(unsigned long long)video_max_read_ms,(unsigned long long)prefetched_bytes,
        (unsigned long long)startup_ms,(unsigned long long)startup_bytes,
        gpu_used,gpu_verified,gpu_failure,(unsigned long long)timing.max_submit_ms,
        (unsigned long long)timing.max_collect_ms,(unsigned long long)timing.split_jobs,
        (unsigned long long)timing.work_ms,(unsigned long long)prepared_frames,(unsigned long long)overlap_publishes,
        (unsigned long long)timing.wait_sleeps,(unsigned long long)timing.wait_ms,cpu_permille,
        (unsigned long long)color_queued,(long long)completed,(unsigned long long)color_busy,color_error,
        (unsigned long long)timing.direct,(unsigned long long)timing.readbacks,(unsigned long long)direct_queued,(unsigned long long)overlay_queued);
    if(n>0&&n<(int)sizeof(text))native_call(138,(uint64_t)"/home/video-status.txt",(uint64_t)text,n);
}
extern "C" void doom_io_service(){poll();}
extern "C" void doom_platform_exit(int code){native_call(60,code);for(;;){}}
static void note(const char*s){native_copy(message,sizeof(message),s);dirty=true;}
static void close_stream(){if(stream){while(NativeAudio::control(NativeAudio::Close)==-2)native_call(35,1);}stream=false;}
static void reset_playback(bool keep_picture=false){
    if(!keep_picture)current_yuv=nullptr;
    for(auto& f:frames){
        if(&f==current_yuv)continue;
        if(f.surface)media_surface_drop(f.surface);
        f.surface=nullptr;f.token=0;
    }
    // A stopped or seeking player can repaint its retained frame without a
    // readback. Begin the eight-entry queue after that slot.
    head=current_yuv?(current_yuv-frames+1)%9:0;
    prepared=nullptr;close_stream();pending=sent=count=0;submitted=0;resampler={};
    started=video_eof=ended=audio_starved=picture_ready=false;audio_eof=!audio_media;
    video_last_present_ms=published_at=0;published_pts=-1;source_previous_pts=-1;
}
static void close_media(bool keep_picture=false){
    close_stream();if(media)write_status();reset_playback(keep_picture);
    media_close(media);media_close(audio_media);media=audio_media=nullptr;
    if(fd>=0)sys_close(fd);fd=-1;paused=false;
}
static void fail(const char*s){char saved[192];native_copy(saved,sizeof(saved),s);close_media();opening=false;has_error=true;note(saved);}
static ReadBlock* cached(int64_t base){
    if(read_blocks)for(unsigned i=0;i<cache_blocks;++i)if(read_blocks[i].base==base)return &read_blocks[i];
    return nullptr;
}
static unsigned block_bytes(int64_t base){
    return file_size-base<65536?file_size-base:65536;
}
// A speculative fill performs one bounded read. Demand resumes partial blocks
// at their exact offset, even if the other cursor has since moved the fd.
static int fill_block(ReadBlock*&block,int64_t base,bool speculative){
    if(!ensure_read_cache())return -5;
    uint64_t begin=video_clock_ms();
    if(!block){
        ++video_read_misses;
        block=&read_blocks[0];
        for(unsigned i=0;i<cache_blocks;++i){auto& b=read_blocks[i];if(b.base<0||b.used<block->used)block=&b;}
        block->base=base;block->size=0;
    }
    block->used=++read_serial;
    int64_t at=base+block->size;
    if(sys_lseek(fd,at,0)!=at)return -5;
    unsigned want=block_bytes(base);
    while(block->size<want){
        unsigned chunk=want-block->size;if(chunk>16384)chunk=16384;
        int64_t n=(int64_t)sys_read(fd,(char*)block->data+block->size,chunk);
        if(n<=0||n>chunk)return -5;
        block->size+=n;video_read_bytes+=n;
        if(speculative)prefetched_bytes+=n;
        service_io();if(exiting)return -1;
        if(speculative)break;
        if(started&&block->size<want)native_call(35,1);
    }
    uint64_t cost=video_clock_ms()-begin;if(cost>video_max_read_ms)video_max_read_ms=cost;
    return 0;
}
// Start with roughly one second on fast media. Keep extra runway on
// slow storage, then maintain a bounded rolling window for all file sizes.
static bool read_ahead(bool startup){
    if(fd<0||prefetch_failed||video_cursor.at>=file_size)return false;
    int64_t base=video_cursor.at&~int64_t(65535);
    unsigned blocks=cache_blocks/2;
    if(startup&&duration>0&&video_max_read_ms<40){
        int64_t bytes_per_ms=file_size/duration;
        if(bytes_per_ms<4096){
            unsigned target=(bytes_per_ms*1000+65535)/65536;
            blocks=target<8?8:target;
        }
    }
    for(unsigned i=0;i<blocks&&base<file_size;++i){
        ReadBlock*b=cached(base);
        if(!b||b->size<block_bytes(base)){
            unsigned before=b?b->size:0;
            if(fill_block(b,base,!startup)<0){prefetch_failed=true;return false;}
            if(startup)prefetched_bytes+=b->size-before;
            return true;
        }
        if(file_size-base<=65536)break;
        base+=65536;
    }
    return false;
}
static int read_media(void*opaque,uint8_t*buf,int size){
    poll();if(exiting)return -1;
    auto*c=(MediaCursor*)opaque;if(size<=0||c->at<0)return -5;
    if(c->at>=file_size)return -541478725;
    if(size>32768)size=32768;if(size>file_size-c->at)size=file_size-c->at;
    unsigned done=0;
    while(done<(unsigned)size){
        int64_t base=c->at&~int64_t(65535);ReadBlock*block=nullptr;
        block=cached(base);
        unsigned need=(unsigned)(c->at-base)+size-done;
        if(need>block_bytes(base))need=block_bytes(base);
        if(block&&block->size>=need)++video_read_hits;
        else {int r=fill_block(block,base,false);if(r<0)return r;}
        unsigned offset=c->at-base,n=block->size-offset;if(n>(unsigned)size-done)n=size-done;
        if(!n)return -5;memcpy(buf+done,block->data+offset,n);c->at+=n;done+=n;block->used=++read_serial;
    }
    return done;
}
static int64_t seek_media(void*opaque,int64_t off,int whence){
    if(whence==0x10000)return file_size; // AVSEEK_SIZE
    whence&=~0x20000;
    if(whence<0||whence>2)return -1;auto*c=(MediaCursor*)opaque;
    int64_t base=whence==1?c->at:whence==2?file_size:0;
    if((off<0&&off< -base)||(off>0&&off>INT64_MAX-base))return -1;
    c->at=base+off;return c->at;
}
static int cancel_media(void*){poll();return exiting;}
static void load(const char*candidate){
    if(!candidate||candidate[0]!='/'||native_length(candidate)>=sizeof(path)){note("Choose a readable MP4 video.");return;}
    char next[256];native_copy(next,sizeof(next),candidate);
    file_info info{};if(sys_stat(next,&info)||info.type!=1||!info.size){note("Cannot read that video file.");return;}
    close_media();fd=(int64_t)sys_open(next,0);if(fd<0){note("Cannot open that video file.");return;}
#ifndef VIDEO_PLAYER_TEST
    cpu_start=cpu_end={};
#endif
    gpu_color=native_call(235,window,0,0)==1;
    color_base=gpu_color?native_call(235,window,0,1):0;
    color_retry_at=color_blocked_since=0;
    color_error=gpu_color?0:-1;color_queued=direct_queued=overlay_queued=color_busy=0;
    load_begin=video_clock_ms();startup_ms=startup_bytes=0;
    file_size=info.size;native_copy(path,sizeof(path),next);opening=true;has_error=false;note("Opening video...");render();
    if(!ensure_read_cache()){fail("Not enough memory to open video.");return;}
    prefetch_failed=false;prefetched_bytes=0;video_cursor=audio_cursor={};read_serial=0;
    for(unsigned i=0;i<cache_blocks;++i){auto& b=read_blocks[i];b.base=-1;b.size=0;b.used=0;}
    video_read_misses=video_read_hits=video_read_bytes=video_max_read_ms=0;
    media=media_open_tracks(&video_cursor,read_media,seek_media,cancel_media,1);
    if(!media){fail(media_error());return;}
    if(media_has_audio(media)){audio_media=media_open_tracks(&audio_cursor,read_media,seek_media,cancel_media,2);if(!audio_media){fail(media_error());return;}}
    audio_eof=!audio_media;
    duration=media_duration(media);position=seek_target=clock_base=0;
    prepared_frames=overlap_publishes=0;
    video_frames_decoded=video_frames_presented=video_frames_dropped=0;
    video_audio_starvations=video_max_decode_ms=video_max_convert_ms=video_max_present_gap_ms=video_last_present_ms=0;
    video_max_render_ms=video_frames_published=video_max_publish_gap_ms=video_max_av_lag_ms=published_at=0;
    source_width=source_height=source_step_ms=0;source_previous_pts=published_pts=-1;
    display_width=display_height=0;note("Opening video...");
}
static void seek_to(int64_t target){
    if(!media)return;if(target<0)target=0;if(duration&&target>=duration)target=duration>1?duration-1:0;
    bool hold=paused;reset_playback(true);seek_target=position=clock_base=target;paused=hold;
    if(media_seek(media,target)||(audio_media&&media_seek(audio_media,target))){fail("This video could not seek. Open it again to restart.");return;}
    media_skip_nonref(media,0);
    note(paused?"Paused":"Playing");
}
static int64_t current_position(){
    if(!started||paused)return position;
    if(stream){int64_t played=NativeAudio::control(NativeAudio::Played);if(played>=0)return clock_base+played/192;return position;}
    return clock_base+(int64_t)(video_clock_ms()-wall_base);
}
static void toggle_pause(){
    if(!media){if(path[0])load(path);return;}
    if(ended){seek_to(0);return;}
    position=current_position();paused=!paused;
    if(paused)paused_at=video_clock_ms();else wall_base+=video_clock_ms()-paused_at;
    if(stream)NativeAudio::control(NativeAudio::Pause,paused||!started);
    video_last_present_ms=published_at=0;
    note(paused?"Paused":"Playing");
}
static void convert(VideoFrame&dst,const MediaFrame&f){
    dst.ms=f.ms;dst.w=f.width;dst.h=f.height;dst.full_range=f.full_range;dst.bt709=f.bt709;
    if(dst.surface)media_surface_drop(dst.surface);
    dst.surface=f.surface?media_surface_hold(f.surface):nullptr;
    dst.token=dst.surface?f.token:0;dst.copied=false;
    if(f.surface){
        if(!dst.surface&&media_surface_copy(f.surface,dst.pixels,f.width,f.height)<0)
            memset(dst.pixels,0,f.width*f.height+2*((f.width+1)/2)*((f.height+1)/2));
        return;
    }
    unsigned cw=(f.width+1)/2,ch=(f.height+1)/2;
    uint8_t*planes[]={dst.pixels,dst.pixels+f.width*f.height,dst.pixels+f.width*f.height+cw*ch};
    for(unsigned p=0;p<3;++p){unsigned w=p?cw:f.width,h=p?ch:f.height;
        for(unsigned y=0;y<h;++y)memcpy(planes[p]+y*w,f.planes[p]+y*f.stride[p],w);}
}
static void convert_rgba(const VideoFrame&f,uint32_t* output){
    uint64_t begin=video_clock_ms();unsigned cw=(f.w+1)/2,ch=(f.h+1)/2;
    if(f.surface&&!f.copied){
        if(media_surface_copy(f.surface,f.pixels,f.w,f.h)<0){
            memset(output,0,f.w*f.h*4);return;
        }
        f.copied=true;
    }
    const uint8_t*yp=f.pixels,*up=yp+f.w*f.h,*vp=up+cw*ch;
    int ym=f.full_range?256:298,yo=f.full_range?0:16;
    int rv=f.bt709?(f.full_range?403:459):(f.full_range?359:409);
    int gu=f.bt709?(f.full_range?48:55):(f.full_range?88:100);
    int gv=f.bt709?(f.full_range?120:136):(f.full_range?183:208);
    int bu=f.bt709?(f.full_range?475:541):(f.full_range?454:516);
    for(int y=0;y<f.h;++y)video_convert_row(output+y*f.w,f.w,nullptr,yp+y*f.w,up+(y/2)*cw,vp+(y/2)*cw,yo,ym,rv,gu,gv,bu);
    uint64_t cost=video_clock_ms()-begin;if(cost>video_max_convert_ms)video_max_convert_ms=cost;
}
static bool gpu_picture(const VideoFrame&f){
    return gpu_color&&!((f.w|f.h)&1)&&surface.w<=1920&&surface.h<=1080;
}
static void ensure_rgba(){
    if(!rgba_valid&&current_yuv){convert_rgba(*current_yuv,displayed);rgba_valid=true;}
}
static void show_frame(const VideoFrame&f){
    current_yuv=&f;rgba_valid=false;
    if(prepared==&f){
        auto* old=displayed;displayed=staging;staging=old;rgba_valid=true;
    }else if(!gpu_picture(f))ensure_rgba();
    display_width=f.w;display_height=f.h;
    if(opening){opening=false;note(started?"Playing":"Buffering...");}
}
static bool emit(int16_t l,int16_t r){if(pending+2>sizeof(pcm)/2)return false;pcm[pending++]=l;pcm[pending++]=r;return true;}
static int16_t sample(float v){if(!(v==v))return 0;if(v>=1)return 32767;if(v<=-1)return -32768;return(int16_t)(v*32768);}
static bool audio_frame(const MediaFrame&f){
    if(f.ms+(int64_t)f.samples*1000/f.rate<=seek_target)return true;
    if(resampler.rate&&resampler.rate!=(unsigned)f.rate){fail("Audio rate changed during playback.");return false;}
    resampler.rate=f.rate;
    int skip=f.ms<seek_target?(seek_target-f.ms)*f.rate/1000:0;
    if(!submitted&&!pending&&!resampler.frames){
        // Pad the initial positive audio offset so video and sound share the
        // requested timeline. Reject unreasonable gaps rather than allocate.
        int64_t gap=f.ms-seek_target;if(gap>1500){fail("Audio starts too far from the video timeline.");return false;}
        while(gap-->0)for(unsigned i=0;i<48;++i)if(!emit(0,0)){fail("Audio queue limit exceeded.");return false;}
    }
    for(int i=skip;i<f.samples;++i)if(!resampler.push(sample(f.audio[0][i]),sample(f.audio[1][i]),emit)){fail("Audio queue limit exceeded.");return false;}
    return true;
}
static void present(){
    position=current_position();video_clock_position=position;
    while(count&&frames[head].ms<=position){
        VideoFrame&f=frames[head];bool newer=count>1&&frames[(head+1)%9].ms<=position;
        if(!newer){show_frame(f);video_last_pts=f.ms;++video_frames_presented;dirty=true;
            if(started&&position>f.ms&&(uint64_t)(position-f.ms)>video_max_av_lag_ms)video_max_av_lag_ms=position-f.ms;
            uint64_t now=video_clock_ms();if(video_last_present_ms&&now-video_last_present_ms>video_max_present_gap_ms)video_max_present_gap_ms=now-video_last_present_ms;video_last_present_ms=now;}
        else ++video_frames_dropped;
        prepared=nullptr;
        head=(head+1)%9;--count;
    }
}
// Called inside FFmpeg between VCS dispatch and collection. Only touch
// committed queue entries, never re-enter the decoder or change streams.
extern "C" void video_overlap(){
    if(!media||paused||exiting)return;
    if(started)present();
    if(started&&render_due()){
        render();
        if(!dirty)++overlap_publishes;
    }
    if(count&&!prepared&&!gpu_picture(frames[head])){
        prepared=&frames[head];
        convert_rgba(*prepared,staging);
        ++prepared_frames;
        if(started){
            present();
            if(render_due()){
                render();
                if(!dirty)++overlap_publishes;
            }
        }
    }
}
static void start_clock(){
#ifndef VIDEO_PLAYER_TEST
    cpu_end={};cpu_start=sample_cpu();
#endif
    wall_base=video_clock_ms();clock_base=seek_target;started=true;
    if(!startup_bytes){startup_ms=wall_base-load_begin;startup_bytes=video_read_bytes;}
    video_last_present_ms=published_at=0;
    note("Playing");
}
static void tick(){
    if(!media||paused||ended)return;
    if(audio_media&&!stream&&!audio_eof){
        int64_t r=NativeAudio::control(NativeAudio::Open,0,48000);if(r==-2)return;
        if(r!=48000){fail("Cannot open shared audio output.");return;}stream=true;
        NativeAudio::control(NativeAudio::Pause,1); // Fill before any auto-start.
        NativeAudio::control(NativeAudio::StreamVolume,volume,muted);
    }
    present();uint64_t start=video_clock_ms();
    // Sound has its own demux/decode cursor. Refill it before video, without
    // decoding ahead through pictures or evicting any future display frames.
    for(unsigned work=0;stream&&work<24&&video_clock_ms()-start<12;++work){
        if(pending){
            unsigned bytes=(pending-sent)*2;if(bytes>65536)bytes=65536;
            int64_t n=NativeAudio::control(NativeAudio::TryWrite,(uint64_t)(pcm+sent),bytes);
            if(n==-2||!n)break;
            if(n<0||n>bytes||(n&3)){fail("Audio output failed. Open the video again to retry.");return;}
            sent+=n/2;submitted+=n;
            if(sent<pending)break;pending=sent=0;
        }
        int64_t queued=NativeAudio::control(NativeAudio::Queued);
        if(queued==-2)break;
        if(queued<0){fail("Audio output failed.");return;}
        if(!started&&((picture_ready&&count>=6)||video_eof)&&(queued>=48000||audio_eof)){
            // Keep the mixer paused until a bounded read-ahead window is ready.
            if(!video_eof&&read_ahead(true))return;
            NativeAudio::control(NativeAudio::Queued,1);NativeAudio::control(NativeAudio::Pause,0);
            start_clock();
        }
        if(started&&!audio_eof){bool empty=queued==0;if(empty&&!audio_starved)++video_audio_starvations;audio_starved=empty;}
        if(audio_eof){
            if(!queued){position=current_position();close_stream();clock_base=position;wall_base=video_clock_ms();}break;
        }
        // Let video rebuild its queue before topping off healthy audio.
        if(started&&count<4&&queued>=38400)break;
        if(queued>=57600)break; // 300 ms target, 200 ms reserve before video work.
        MediaFrame f{};int r=media_step(audio_media,&f);
        if(r<0){fail(media_error());return;}
        if(!r){audio_eof=true;if(resampler.frames&&!resampler.finish(emit)){fail("Audio queue limit exceeded.");return;}continue;}
        if(r!=2){fail("Unexpected video packet in audio cursor.");return;}
        if(!audio_frame(f))return;
    }
    present();
    if(stream&&!audio_eof&&NativeAudio::control(NativeAudio::Queued)<38400)return;
    for(unsigned work=0;!video_eof&&count<8&&work<2&&video_clock_ms()-start<12;++work){
        // When software decode misses the timeline, skip non-reference pictures
        // inside the codec. Discarding pixels only after decoding every frame
        // cannot catch up on a machine slower than the source frame rate.
        media_skip_nonref(media,started&&source_previous_pts>=0&&position-source_previous_pts>60);
        MediaFrame f{};uint64_t begin=video_clock_ms();int r=media_step(media,&f);
        uint64_t cost=video_clock_ms()-begin;if(cost>video_max_decode_ms)video_max_decode_ms=cost;
        if(r<0){fail(media_error());return;}
        if(!r){video_eof=true;break;}
        if(r!=1){fail("Unexpected audio packet in video cursor.");return;}
        ++video_frames_decoded;
        source_width=f.width;source_height=f.height;
        if(source_previous_pts>=0&&f.ms>source_previous_pts&&f.ms-source_previous_pts<1000)source_step_ms=f.ms-source_previous_pts;
        source_previous_pts=f.ms;
        position=current_position();
        if(f.ms<seek_target){++video_frames_dropped;continue;}
        if(started)media_report_lag(media,position-f.ms);
        if(!ensure_picture_storage(f.width,f.height)){fail("Not enough memory for video frames.");return;}
        convert(frames[(head+count)%9],f);++count;
        picture_ready=true;
        present();
    }
    if(!started&&!stream&&audio_eof&&(count>=6||video_eof)){
        if(!video_eof&&read_ahead(true))return;
        start_clock();
    }
    if(started&&!video_eof&&count>=5&&video_clock_ms()-start<12&&
       (!stream||audio_eof||NativeAudio::control(NativeAudio::Queued)>=48000))
        read_ahead(false);
    if(video_eof&&audio_eof&&!count&&!stream&&(!duration||position>=duration)){ended=true;note("Finished. Press Play to watch again.");write_status();}
}
// When both queues are healthy and no storage progress was made, wake
// just before the next picture instead of repeatedly scanning the cache.
static unsigned playback_delay(uint64_t start,uint64_t bytes_before){
    uint64_t now=video_clock_ms();
    if(now==start&&started&&count==8&&(!dirty||color_retry_at>now)&&video_read_bytes==bytes_before&&
       (!stream||audio_eof||NativeAudio::control(NativeAudio::Queued)>=48000)){
        int64_t until=frames[head].ms-current_position();
        if(until>2){
            unsigned delay=until>9?8:(unsigned)until-1;
            if(color_retry_at>now&&color_retry_at-now<delay)delay=color_retry_at-now;
            return delay;
        }
    }
    return now==start?1:0;
}
#include "interface.h"
extern "C" void video_main(){
    window=native_call(200,(uint64_t)"Video Player",70,80,800,520);
    surface={(uint32_t*)native_call(203,window),800,520};if(!window||!surface.pixels)doom_platform_exit(1);
    native_enable_resize(window,480,320,surface);interaction_at=video_clock_ms();
    render();char document[256];if(native_call(215,(uint64_t)document,sizeof(document))>0)load(document);
    unsigned frame=0;
    while(!exiting){
        poll();ui_tick();
        if(want_fullscreen){want_fullscreen=false;set_fullscreen(!fullscreen);}
        if(want_open){want_open=false;picker_resume=media&&!paused&&!ended;if(picker.show(false,"/home/")){position=current_position();if(picker_resume){paused=true;paused_at=video_clock_ms();if(stream)NativeAudio::control(NativeAudio::Pause,1);}}}
        if(want_stop){want_stop=false;close_media(true);opening=has_error=false;position=0;note("Stopped. Press Play to restart.");}
        if(want_pause){want_pause=false;toggle_pause();}
        if(seek_delta){seek_to(position+seek_delta);seek_delta=0;}
        if(seek_click>=0){seek_to(seek_click);seek_click=-1;}
        if(picker.window){NativeEvent e{};for(unsigned i=0;i<64&&native_call(205,picker.window,(uint64_t)&e);++i){auto r=picker.event(e,frame);
            if(r==NativeFileDialog::CANCEL){picker.hide();if(picker_resume&&paused)toggle_pause();picker_resume=false;show_controls();dirty=true;}
            else if(r==NativeFileDialog::ACCEPT){char selected[256];native_copy(selected,sizeof(selected),picker.result);picker.hide();load(selected);}}
            picker.tick(frame);if(picker.dirty)picker.render();}
        uint64_t loop_start=video_clock_ms(),bytes_before=video_read_bytes;
        if(!picker.window)tick();
        if(render_due())render();
        ++frame;
        if(!media||paused||ended||picker.window)native_call(35,24);
        else if(unsigned delay=playback_delay(loop_start,bytes_before))native_call(35,delay);
    }
    picker.hide();close_media();native_call(60,0);for(;;){}
}
#ifndef VIDEO_PLAYER_TEST
__asm__(".global _start\n_start:\n xor %rbp,%rbp\n andq $-16,%rsp\n call video_main\n ud2\n");
#endif
