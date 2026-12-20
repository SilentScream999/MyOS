// Native MP4 decoding through the pinned, minimal FFmpeg build (LGPL-2.1+).
#include "media.h"
#include "avc_state.h"
extern long doom_call(unsigned long,unsigned long,unsigned long,unsigned long,unsigned long,unsigned long);
extern uint64_t video_clock_ms(void);
// One video cursor per player process. The capability query starts a new clip.
extern void video_overlap(void);
static int split_avc;
static MediaGpuTiming timing;
MediaGpuTiming media_gpu_timing(void){return timing;}
static int64_t submit_avc(WyzAvc* j){
    if(!j){
        timing=(MediaGpuTiming){0};
        split_avc=doom_call(234,0,1,0,0,0)==1;
        return split_avc?1:doom_call(234,0,0,0,0,0);
    }
    uint64_t start=video_clock_ms(),work=0;
    int64_t result;
    if(split_avc){
        WyzAvcBegin begin={*j,!j->pixels};
        result=doom_call(234,(uintptr_t)&begin,sizeof(begin),0,0,0);
        if(result>0){
            WyzAvcCollect collect={(uint64_t)result,j->pixels};
            uint64_t posted=video_clock_ms();
            video_overlap();
            uint64_t before=video_clock_ms();
            work=before-posted;
            // Poll once per tick while VCS is busy. Bound retries and leave
            // the engine timeout and reset policy with the blocking collector.
            unsigned retries=0;
            do{
                result=doom_call(234,(uintptr_t)&collect,sizeof(collect),retries<16,0,0);
                if(result!=WYZ_AVC_PENDING)break;
                uint64_t wait=video_clock_ms();
                doom_call(35,1,0,0,0,0);
                timing.wait_ms+=video_clock_ms()-wait;
                ++timing.wait_sleeps;
                ++retries;
            }while(retries<=16);
            uint64_t cost=video_clock_ms()-before;
            if(cost>timing.max_collect_ms)timing.max_collect_ms=cost;
            ++timing.split_jobs;
            timing.work_ms+=work;
        }
    }else result=doom_call(234,(uintptr_t)j,sizeof(*j),0,0,0);
    uint64_t elapsed=video_clock_ms()-start-work;
    if(elapsed>timing.max_submit_ms)timing.max_submit_ms=elapsed;
    return result;
}
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/cpu.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libavutil/mem.h>
#include <libavutil/samplefmt.h>
// FFmpeg prediction and the player queue independently retain this buffer.
// Only the last unref releases the user hold. RCS retains its own kernel pin.
static int surface_op(WyzSurface* s,uint8_t* dst){
    WyzAvcSurface op={s->token,(uintptr_t)dst,s->w*s->h*3/2};
    long rc;
    do{
        rc=doom_call(234,(uintptr_t)&op,sizeof(op),0,0,0);
        if(rc==-3)doom_call(35,1,0,0,0,0);
    }while(rc==-3);
    return rc;
}
static void release_surface(void* opaque,uint8_t* data){
    WyzSurface* s=(WyzSurface*)data;
    if(s->token)surface_op(s,NULL);
    av_free(data);
}
AVBufferRef* wyz_surface_new(unsigned w,unsigned h){
    WyzSurface* s=av_mallocz(sizeof(*s));
    if(!s)return NULL;
    s->w=w;s->h=h;
    AVBufferRef* ref=av_buffer_create((uint8_t*)s,sizeof(*s),release_surface,NULL,0);
    if(!ref)av_free(s);
    return ref;
}
void* media_surface_hold(void* ref){return av_buffer_ref(ref);}
void media_surface_drop(void* ref){AVBufferRef* r=ref;av_buffer_unref(&r);}
int wyz_surface_read(WyzSurface* s,uint8_t** planes,const int* stride,unsigned w,unsigned h){
    static uint8_t* nv12;
    static unsigned capacity;
    unsigned bytes=s->w*s->h*3/2;
    if(bytes>capacity){
        uint8_t* next=av_realloc(nv12,bytes);if(!next)return -1;
        nv12=next;capacity=bytes;
    }
    if(w>s->w||h>s->h||surface_op(s,nv12))return -1;
    ++timing.readbacks;
    for(unsigned y=0;y<h;++y)memcpy(planes[0]+y*stride[0],nv12+y*s->w,w);
    for(unsigned y=0;y<h/2;++y){
        const uint8_t* uv=nv12+(s->h+y)*s->w;
        for(unsigned x=0;x<w/2;++x){
            planes[1][y*stride[1]+x]=uv[2*x];
            planes[2][y*stride[2]+x]=uv[2*x+1];
        }
    }
    return 0;
}
int media_surface_copy(void* ref,uint8_t* dst,unsigned w,unsigned h){
    AVBufferRef* r=ref;
    uint8_t* planes[]={dst,dst+w*h,dst+w*h+w*h/4};
    int stride[]={(int)w,(int)w/2,(int)w/2};
    return wyz_surface_read((WyzSurface*)r->data,planes,stride,w,h);
}
struct Media {
    AVFormatContext *format;
    AVIOContext *io;
    AVCodecContext *video,*audio,*receiving;
    AVPacket *packet;
    AVFrame *frame;
    int vi,ai,eof,flushed_video,flushed_audio,packet_pending;
    int64_t origin;
    WyzAvcState gpu;
    unsigned late_frames;
};
// FFmpeg retains each decoded reference, so the next slice can resume in software.
void media_report_lag(Media*m,int64_t lag){
    if(!m->gpu.used||m->gpu.failure)return;
    if(lag<=100)m->late_frames=0;
    else if(++m->late_frames>=3)m->gpu.failure=-10;
}
void media_gpu_stats(Media*m,unsigned*used,unsigned*verified,int*failure){
    *used=m->gpu.used;*verified=m->gpu.verified;*failure=m->gpu.failure;
}
static const char* error="Cannot open this video.";
const char* media_error(void){return error;}
static void quiet(void*a,int b,const char*c,va_list d){(void)a;(void)b;(void)c;(void)d;}
static AVCodecContext* decoder(AVStream*s){
    const AVCodec*c=avcodec_find_decoder(s->codecpar->codec_id);
    if(!c)return NULL;
    AVCodecContext*ctx=avcodec_alloc_context3(c);
    if(!ctx)return NULL;
    ctx->thread_count=1;
    // H.264 codes whole macroblocks. A visible 1080-line picture can have
    // 1088 coded lines. Keep the separate visible-frame checks below.
    ctx->max_pixels=1920*1088;
    if(avcodec_parameters_to_context(ctx,s->codecpar)<0||avcodec_open2(ctx,c,NULL)<0){avcodec_free_context(&ctx);return NULL;}
    return ctx;
}
void media_close(Media*m){
    if(!m)return;
    avcodec_free_context(&m->video);avcodec_free_context(&m->audio);
    av_packet_free(&m->packet);av_frame_free(&m->frame);
    avformat_close_input(&m->format);
    if(m->io){av_freep(&m->io->buffer);avio_context_free(&m->io);}
    av_free(m->gpu.pixels);av_free(m);
}
Media*media_open(void*opaque,MediaRead read,MediaSeek seek,MediaCancel cancel){return media_open_tracks(opaque,read,seek,cancel,3);}
Media*media_open_tracks(void*opaque,MediaRead read,MediaSeek seek,MediaCancel cancel,unsigned mask){
    if(!(mask&3)||(mask&~7u))return NULL;
    av_log_set_callback(quiet);av_max_alloc(48*1024*1024);
    // Baseline x86-64 SIMD only. The kernel saves FXSAVE state, not AVX/YMM.
    av_force_cpu_flags(AV_CPU_FLAG_MMX|AV_CPU_FLAG_MMXEXT|AV_CPU_FLAG_SSE|AV_CPU_FLAG_SSE2|AV_CPU_FLAG_CMOV);
    Media*m=av_mallocz(sizeof(*m));if(!m)return NULL;m->vi=m->ai=-1;
    m->format=avformat_alloc_context();uint8_t*buf=av_malloc(32768);
    if(!m->format||!buf){av_free(buf);media_close(m);return NULL;}
    m->io=avio_alloc_context(buf,32768,0,opaque,read,NULL,seek);
    if(!m->io){av_free(buf);media_close(m);return NULL;}
    m->format->pb=m->io;m->format->flags|=AVFMT_FLAG_CUSTOM_IO;
    m->format->interrupt_callback=(AVIOInterruptCB){cancel,opaque};
    m->format->probesize=1024*1024;m->format->max_analyze_duration=2000000;
    const AVInputFormat*mov=av_find_input_format("mov");
    if(avformat_open_input(&m->format,NULL,mov,NULL)<0){error="Invalid or unsupported MP4 container.";goto fail;}
    // MOV provides codec configuration and sample tables; no blocking whole-file probe.
    if(m->format->nb_streams>16){error="Too many tracks in this MP4.";goto fail;}
    for(unsigned i=0;i<m->format->nb_streams;++i){
        AVCodecParameters*p=m->format->streams[i]->codecpar;
        if(p->codec_type==AVMEDIA_TYPE_VIDEO&&m->vi<0){
            if(p->codec_id!=AV_CODEC_ID_H264||p->width<=0||p->height<=0||p->width>1920||p->height>1080){error="Use H.264 video up to 1920 x 1080.";goto fail;}
            m->vi=i;
        }else if(p->codec_type==AVMEDIA_TYPE_AUDIO&&m->ai<0){
            if(p->codec_id!=AV_CODEC_ID_AAC||p->ch_layout.nb_channels<1||p->ch_layout.nb_channels>2||p->sample_rate<8000||p->sample_rate>48000){error="Use mono/stereo AAC audio at 8-48 kHz.";goto fail;}
            m->ai=i;
        }
    }
    if(m->vi<0&&(!(mask&4)||m->ai<0)){error="This MP4 contains no H.264 video track.";goto fail;}
    if((mask&1)&&m->vi>=0)m->video=decoder(m->format->streams[m->vi]);
    if(m->video&&submit_avc(NULL)==1){
        m->gpu.pixels=av_malloc(1920*1088*3/2);
        if(m->gpu.pixels){m->gpu.direct=split_avc&&doom_call(234,0,2,0,0,0)==WYZ_AVC_SURFACES;
            m->gpu.submit=submit_avc;m->video->opaque=&m->gpu;}
        else m->gpu.failure=-8;
    }else m->gpu.failure=-1;
    if((mask&2)&&m->ai>=0)m->audio=decoder(m->format->streams[m->ai]);
    for(unsigned i=0;i<m->format->nb_streams;++i)
        if(!((m->video&&(int)i==m->vi)||(m->audio&&(int)i==m->ai)))m->format->streams[i]->discard=AVDISCARD_ALL;
    m->packet=av_packet_alloc();m->frame=av_frame_alloc();
    if(((mask&1)&&m->vi>=0&&!m->video)||((mask&2)&&m->ai>=0&&!m->audio)||!m->packet||!m->frame){error="Cannot initialize video/audio decoder (or out of memory).";goto fail;}
    m->origin=m->format->start_time==AV_NOPTS_VALUE?0:m->format->start_time/1000;
    return m;
fail:media_close(m);return NULL;
}
int media_video_size(Media*m,unsigned*w,unsigned*h){
    *w=*h=0;if(!m||m->vi<0)return 0;
    AVCodecParameters*p=m->format->streams[m->vi]->codecpar;*w=p->width;*h=p->height;return 1;
}
int media_audio_format(Media*m,unsigned*rate,unsigned*channels){
    *rate=*channels=0;if(!m||m->ai<0)return 0;
    AVCodecParameters*p=m->format->streams[m->ai]->codecpar;*rate=p->sample_rate;*channels=p->ch_layout.nb_channels;return 1;
}
int media_has_audio(Media*m){return m&&m->ai>=0;}
void media_skip_nonref(Media*m,int enabled){if(m&&m->video)m->video->skip_frame=enabled?AVDISCARD_NONREF:AVDISCARD_DEFAULT;}
int64_t media_duration(Media*m){
    if(!m)return 0;
    if(m->format->duration>0)return m->format->duration/1000;
    int64_t end=0;
    for(unsigned i=0;i<m->format->nb_streams;++i){AVStream*s=m->format->streams[i];
        if(s->duration>0&&s->duration!=AV_NOPTS_VALUE){int64_t n=av_rescale_q(s->duration,s->time_base,(AVRational){1,1000});if(n>end)end=n;}}
    return end;
}
static int frame(Media*m,MediaFrame*out){
    AVFrame*f=m->frame;int video=m->receiving==m->video;
    int index=video?m->vi:m->ai;
    int64_t pts=f->best_effort_timestamp;
    if(pts==AV_NOPTS_VALUE)pts=f->pts;
    if(pts==AV_NOPTS_VALUE){error="MP4 track is missing presentation timestamps.";return -1;}
    *out=(MediaFrame){0};out->ms=av_rescale_q(pts,m->format->streams[index]->time_base,(AVRational){1,1000})-m->origin;
    if(video){
        if((f->format!=AV_PIX_FMT_YUV420P&&f->format!=AV_PIX_FMT_YUVJ420P)||f->width<1||f->height<1||f->width>1920||f->height>1080){error="Use 8-bit H.264 YUV 4:2:0 video.";return -1;}
        out->width=f->width;out->height=f->height;
        out->full_range=f->color_range==AVCOL_RANGE_JPEG||f->format==AV_PIX_FMT_YUVJ420P;
        out->bt709=f->colorspace==AVCOL_SPC_BT709;
        if(m->gpu.direct&&f->opaque_ref){
            out->surface=f->opaque_ref;
            out->token=((WyzSurface*)f->opaque_ref->data)->token;
            ++timing.direct;
            return 1;
        }
        for(int i=0;i<3;++i){out->planes[i]=f->data[i];out->stride[i]=f->linesize[i];}
        return 1;
    }
    if(f->format!=AV_SAMPLE_FMT_FLTP||f->ch_layout.nb_channels<1||f->ch_layout.nb_channels>2||f->nb_samples>8192||f->sample_rate<8000||f->sample_rate>48000){error="Unsupported AAC sample format.";return -1;}
    out->samples=f->nb_samples;out->rate=f->sample_rate;out->channels=f->ch_layout.nb_channels;
    out->audio[0]=(float*)f->extended_data[0];out->audio[1]=(float*)f->extended_data[out->channels==2?1:0];
    return 2;
}
int media_step(Media*m,MediaFrame*out){
    for(unsigned work=0;work<64;++work){
        if(m->receiving){
            int r=avcodec_receive_frame(m->receiving,m->frame);
            if(!r)return frame(m,out);
            if(r!=AVERROR(EAGAIN)&&r!=AVERROR_EOF){error="Damaged or unsupported compressed frame.";return -1;}
            m->receiving=NULL;
        }
        if(m->packet_pending){
            AVCodecContext*c=m->packet->stream_index==m->vi?m->video:m->audio;
            int r=avcodec_send_packet(c,m->packet);
            if(r==AVERROR(EAGAIN)){m->receiving=c;continue;}
            av_packet_unref(m->packet);m->packet_pending=0;
            if(r<0){error="Damaged compressed packet.";return -1;}m->receiving=c;continue;
        }
        if(m->eof){
            AVCodecContext*c=NULL;
            if(m->video&&!m->flushed_video){m->flushed_video=1;c=m->video;}
            else if(m->audio&&!m->flushed_audio){m->flushed_audio=1;c=m->audio;}
            if(!c)return 0;
            if(avcodec_send_packet(c,NULL)<0){error="Could not drain decoder.";return -1;}m->receiving=c;continue;
        }
        int r=av_read_frame(m->format,m->packet);
        if(r==AVERROR_EOF){m->eof=1;continue;}
        if(r<0){error="Could not read MP4 packet.";return -1;}
        if(!((m->video&&m->packet->stream_index==m->vi)||(m->audio&&m->packet->stream_index==m->ai))){av_packet_unref(m->packet);continue;}
        if(m->packet->size>4*1024*1024){av_packet_unref(m->packet);error="Compressed frame exceeds the 4 MiB limit.";return -1;}
        m->packet_pending=1;
    }
    error="MP4 contains too many empty packets.";return -1;
}
int media_seek(Media*m,int64_t ms){
    if(!m||ms<0||ms>INT64_MAX/1000-m->origin)return -1;
    if(av_seek_frame(m->format,-1,(ms+m->origin)*1000,AVSEEK_FLAG_BACKWARD)<0)return -1;
    m->late_frames=0;m->gpu.token=0;m->gpu.reference=NULL;
    if(m->video)avcodec_flush_buffers(m->video);if(m->audio)avcodec_flush_buffers(m->audio);
    av_packet_unref(m->packet);av_frame_unref(m->frame);
    m->receiving=NULL;m->packet_pending=m->eof=m->flushed_audio=m->flushed_video=0;return 0;
}
