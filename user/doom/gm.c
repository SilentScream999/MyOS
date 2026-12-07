/* Sampled General MIDI backend. GPL-2.0-or-later; TinySoundFont is MIT. */
#include "libc/doom_libc.h"
#include "gm_math.h"
#include "gm.h"
#define TSF_NO_STDIO
#define TSF_IMPLEMENTATION
#define TSF_MALLOC malloc
#define TSF_REALLOC realloc
#define TSF_FREE free
#define TSF_MEMCPY memcpy
#define TSF_MEMSET memset
#define TSF_POW gm_pow
#define TSF_POWF(x,y) ((float)gm_pow(x,y))
#define TSF_EXPF(x) ((float)gm_exp(x))
#define TSF_LOG gm_log
#define TSF_TAN gm_tan
#define TSF_LOG10(x) (gm_log(x)*.4342944819032518)
#define TSF_SQRT gm_sqrt
#define TSF_SQRTF gm_sqrt
#include "../../third_party/tinysoundfont/tsf.h"

static tsf* synth;
typedef struct { FILE*f;unsigned char*cache;unsigned at,base,count,size;int failed; } FontReader;
static int font_read(void*ctx,void*out,unsigned n){
    FontReader*r=ctx;unsigned done=0;if(r->failed||n>r->size-r->at)return 0;
    while(done<n){
        if(r->at<r->base||r->at>=r->base+r->count){
            if(doom_call(8,r->f->fd,r->at,SEEK_SET,0,0)<0){r->failed=1;return 0;}
            unsigned want=r->size-r->at;if(want>65536)want=65536;
            doom_io_service();long got=doom_call(0,r->f->fd,(unsigned long)r->cache,want,0,0);doom_io_service();
            if(got<=0||(unsigned long)got>want){r->failed=1;return 0;}r->base=r->at;r->count=got;
        }
        unsigned take=r->base+r->count-r->at;if(take>n-done)take=n-done;
        memcpy((char*)out+done,r->cache+r->at-r->base,take);r->at+=take;done+=take;
    }return n;
}
static int font_skip(void*ctx,unsigned n){FontReader*r=ctx;if(n>r->size-r->at){r->failed=1;return 0;}r->at+=n;return 1;}
int doom_gm_init(void){
    if(synth)return 1;
    FILE*f=fopen("/share/doom/TimGM6mb.sf2","rb");if(!f)return 0;
    long size=doom_call(8,f->fd,0,SEEK_END,0,0);
    if(size<12||size>16*1024*1024){fclose(f);return 0;}
    FontReader r={f,malloc(65536),0,0,0,(unsigned)size,0};if(!r.cache){fclose(f);return 0;}
    struct tsf_stream stream={&r,font_read,font_skip};synth=tsf_load(&stream);
    free(r.cache);fclose(f);
    if(r.failed||!synth||!tsf_set_max_voices(synth,64)){if(synth)tsf_close(synth);synth=NULL;return 0;}
    return 1;
}
void doom_gm_reset(int rate){
    if(!synth)return;tsf_reset(synth);tsf_set_output(synth,TSF_STEREO_INTERLEAVED,rate,-6);
    // Finish the previous song's short release tails before applying new notes.
    short discard[1024];tsf_render_short(synth,discard,512,0);
    for(int i=0;i<16;++i){tsf_channel_set_presetnumber(synth,i,0,i==9);tsf_channel_set_volume(synth,i,100.f/127.f);}
}
void doom_gm_event(unsigned type,unsigned ch,unsigned a,unsigned b){
    if(!synth)return;
    if(type==0x90)tsf_channel_note_on(synth,ch,a,b/127.f);
    else if(type==0x80)tsf_channel_note_off(synth,ch,a);
    else if(type==0xc0)tsf_channel_set_presetnumber(synth,ch,a,ch==9);
    else if(type==0xb0)tsf_channel_midi_control(synth,ch,a,b);
    else if(type==0xe0)tsf_channel_set_pitchwheel(synth,ch,a+(b<<7));
}
void doom_gm_render(short*p,unsigned n){if(synth)tsf_render_short(synth,p,n,0);else memset(p,0,n*4);}
void doom_gm_close(void){if(synth)tsf_close(synth);synth=NULL;}
