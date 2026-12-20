#ifndef WYZAR_MEDIA_H
#define WYZAR_MEDIA_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Media Media;
typedef struct MediaFrame {
    int64_t ms;
    int width,height,rate,channels,samples;
    const uint8_t *planes[3];
    int stride[3];
    const float *audio[2];
    int full_range,bt709;
    void* surface; // borrowed until next media_step
    uint64_t token;
} MediaFrame;
// Custom bounded reads; no FFmpeg file/network protocols are compiled in.
typedef int (*MediaRead)(void*,uint8_t*,int);
typedef int64_t (*MediaSeek)(void*,int64_t,int);
typedef int (*MediaCancel)(void*);
Media* media_open(void*,MediaRead,MediaSeek,MediaCancel);
// Independent cursors let the player refill sound without decoding video or
// replacing queued pictures. mask: 1 video, 2 audio, 3 both (adapter tests).
// Bit 4 additionally permits an audio-only container for browser playback.
Media* media_open_tracks(void*,MediaRead,MediaSeek,MediaCancel,unsigned mask);
void* media_surface_hold(void*);
void media_surface_drop(void*);
int media_surface_copy(void*,uint8_t*,unsigned,unsigned);
void media_close(Media*);
int media_video_size(Media*,unsigned*,unsigned*);
int media_audio_format(Media*,unsigned*,unsigned*);
// 1 video, 2 planar float audio, 0 end, -1 unsupported/damaged data.
int media_step(Media*,MediaFrame*);
int media_has_audio(Media*);
void media_report_lag(Media*,int64_t);
typedef struct MediaGpuTiming {
    uint64_t max_submit_ms,max_collect_ms,split_jobs,work_ms,wait_sleeps,wait_ms,direct,readbacks;
} MediaGpuTiming;
MediaGpuTiming media_gpu_timing(void);
void media_gpu_stats(Media*,unsigned*,unsigned*,int*);
int64_t media_duration(Media*);
int media_seek(Media*,int64_t ms);
void media_skip_nonref(Media*,int enabled);
const char* media_error(void);
#ifdef __cplusplus
}
#endif
#endif
