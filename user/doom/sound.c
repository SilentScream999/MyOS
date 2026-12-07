/* Doom DMX sound effects -> bounded stereo PCM mixer. GPL-2.0-or-later. */
#include "libc/doom_libc.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"
#include "doomgeneric.h"
#include "music.h"
typedef struct {const unsigned char*data;unsigned length,rate;} Sample;
typedef struct {Sample sample;uint64_t position;unsigned step;int left,right,active;} Channel;
static Channel channels[16];
static int opened,rate,armed;
static unsigned retry_left;
static uint32_t retry_at;
static const char* sound_notice;
static const char* last_failure;
static long last_error;
// Process-local counters used by the integration test; not a syscall ABI.
unsigned doom_sound_started,doom_sound_peak;
unsigned doom_sound_recoveries;
unsigned doom_sound_max_gap_ms;
unsigned doom_sound_max_mix_ms;
static uint32_t last_service_ms;
int use_libsamplerate=0;
float libsamplerate_scale=1.0f;
static int16_t pcm[1024*2];
static unsigned pending,offset;
static long audio(unsigned action,unsigned long arg,unsigned long bytes){return doom_call(224,action,arg,bytes,0,0);}
const char* doom_sound_notice(void){return sound_notice;}
static void status(const char*stage,long result){
    // Only write before DMA starts or after it has stopped. A diagnostic flush
    // during live playback could itself exhaust the short interactive queue.
    char text[512];long mixer=audio(6,0,0);
    int size=snprintf(text,sizeof(text),"Doom audio\nStage: %s\nResult: %ld\nLast failure: %s (%ld)\nPCM rate: %d\nEffects started: %u\nMixed peak: %u\nRecoveries: %u\nLongest service gap ms: %u\nLongest mix batch ms: %u\nMaster volume: %ld\nMaster muted: %ld\nMusic: %s\nMusic notes: %u\nMusic peak: %u\n",
        stage,result,last_failure?last_failure:"none",last_error,rate,doom_sound_started,doom_sound_peak,doom_sound_recoveries,doom_sound_max_gap_ms,doom_sound_max_mix_ms,mixer<0?-1:mixer&255,mixer<0?-1:(mixer>>8)&1,doom_music_backend(),doom_music_notes,doom_music_peak);
    doom_call(138,(unsigned long)"/home/doom/audio-status.txt",(unsigned long)text,size,0,0);
}
void doom_sound_report_backend(void){if(opened&&!armed)status("music ready",rate);}
void doom_sound_close(void){
    if(opened)for(unsigned attempt=0;attempt<32;++attempt){if(audio(10,0,0)!=-2)break;doom_call(35,1,0,0,0,0);}
    opened=armed=0;retry_left=0;pending=offset=0;memset(channels,0,sizeof(channels));
}
static boolean init(boolean prefix){
    (void)prefix;long actual=-2;sound_notice=NULL;last_failure=NULL;last_error=0;retry_left=0;rate=0;armed=0;
    // The service and other clients share the busy result. Bound retries so an
    // actual exclusive owner cannot stall startup indefinitely.
    for(unsigned attempt=0;attempt<16;++attempt){actual=audio(7,0,48000);if(actual!=-2)break;doom_call(35,2,0,0,0,0);}
    if(actual!=44100&&actual!=48000){
        sound_notice=actual==-2?"Sound busy: stop other audio apps, then restart Doom.":"Sound unavailable. See /home/doom/audio-status.txt.";
        status("open failed",actual);return false;
    }
    rate=actual;opened=1;status("opened",actual);return true;
}
static void failed(const char*stage,long result){
    doom_sound_close();last_failure=stage;last_error=result;
    sound_notice="Sound interrupted; retrying on the next effect.";
    retry_left=3;retry_at=DG_GetTicksMs()+1000;status(stage,result);
}
int doom_sound_music_open(void){return opened||init(true);}
static void recover(void){
    if(!retry_left||(int32_t)(DG_GetTicksMs()-retry_at)<0)return;
    --retry_left;retry_at=DG_GetTicksMs()+1000;
    long actual=audio(7,0,48000);
    if(actual!=44100&&actual!=48000){
        if(!retry_left)sound_notice="Sound unavailable. See /home/doom/audio-status.txt.";
        status("reopen failed",actual);return;
    }
    rate=actual;opened=1;armed=0;retry_left=0;sound_notice=NULL;++doom_sound_recoveries;
    status("reopened",actual);
}
static int lump(sfxinfo_t*sfx){char name[12];snprintf(name,sizeof(name),"ds%s",sfx->name);return W_CheckNumForName(name);}
static unsigned le16(const unsigned char*p){return p[0]|p[1]<<8;}
static unsigned le32(const unsigned char*p){return p[0]|p[1]<<8|p[2]<<16|(unsigned)p[3]<<24;}
static void params(int c,int vol,int sep){if(c<0||c>=16)return;if(vol<0)vol=0;if(vol>127)vol=127;if(sep<0)sep=0;if(sep>254)sep=254;channels[c].left=vol*(254-sep)/254;channels[c].right=vol*sep/254;}
static int start(sfxinfo_t*sfx,int c,int vol,int sep){
    if(!opened)recover();
    if(!opened||c<0||c>=16)return -1;int num=sfx->lumpnum;if(num<0)num=lump(sfx);if(num<0)return -1;
    unsigned size=W_LumpLength(num);if(size<8)return -1;const unsigned char*p=W_CacheLumpNum(num,PU_STATIC);
    unsigned hz=le16(p+2),count=le32(p+4);if(le16(p)!=3||hz<4000||hz>48000||count>size-8||count<=32)return -1;
    // DMX pads 16 samples at either end. Exclude padding from playback.
    Channel*ch=&channels[c];ch->sample=(Sample){p+24,count-32,hz};ch->position=0;ch->step=((uint64_t)hz<<16)/rate;ch->active=1;params(c,vol,sep);
    if(!armed)last_service_ms=DG_GetTicksMs();armed=1;++doom_sound_started;return c;
}
static void stop(int c){if(c>=0&&c<16)channels[c].active=0;}
static boolean playing(int c){return c>=0&&c<16&&channels[c].active;}
static int16_t clamp(int x){return x<-32768?-32768:x>32767?32767:x;}
void doom_sound_pump(void){
    // Engine/level startup can block on USB WAD reads. Do not start DMA with
    // silence before the first actual effect has been loaded and accepted.
    if(doom_music_active()){
        if(!opened)recover();
        if(!armed)last_service_ms=DG_GetTicksMs();
        if(opened)armed=1;
    }
    if(!opened||!armed)return;
    uint32_t now=DG_GetTicksMs(),gap=now-last_service_ms;last_service_ms=now;
    if(gap>doom_sound_max_gap_ms)doom_sound_max_gap_ms=gap;
    // Normal hardware keeps the interactive ~85 ms queue. A software OPL
    // emulator can be much slower under CPU emulation. Reserve eight measured
    // synthesis batches there, capped at 350 ms, before starting DMA. This
    // cushion also covers uneven frame/presentation costs without imposing
    // emulator latency on machines that synthesize quickly.
    for(unsigned batch=0;batch<8;++batch){
        if(pending){long n=audio(13,(unsigned long)((char*)pcm+offset),pending);
            // -2 also means the shared audio worker temporarily owns hardware.
            // Preserve pending PCM and retry next tick, like Music Player.
            if(n==-2)return;
            if(n<0){failed("write failed",n);return;}if(!n)return;offset+=n;pending-=n;if(pending)return;}
        long queued=audio(15,0,0);if(queued<0){failed("queue query failed",queued);return;}
        unsigned target=rate*4/12;
        if(doom_music_active()){
            unsigned ms=doom_sound_max_mix_ms>43?350:doom_sound_max_mix_ms*8;
            unsigned music_target=(unsigned)rate*4*ms/1000;
            if(music_target>target)target=music_target;
        }
        if(queued>=target){long start_result=audio(15,1,0);if(start_result<0&&start_result!=-2)failed("start failed",start_result);return;}
        uint32_t mix_begin=DG_GetTicksMs();
        for(unsigned i=0;i<1024;++i){int left=0,right=0;
            doom_music_sample(rate,&left,&right);
            for(unsigned c=0;c<16;++c){Channel*ch=&channels[c];if(!ch->active)continue;unsigned at=ch->position>>16;
                if(at>=ch->sample.length){ch->active=0;continue;}
                int value=(int)ch->sample.data[at]-128;left+=value*ch->left;right+=value*ch->right;ch->position+=ch->step;}
            pcm[i*2]=clamp(left);pcm[i*2+1]=clamp(right);
            unsigned peak=abs(pcm[i*2]);if(peak>doom_sound_peak)doom_sound_peak=peak;}
        uint32_t mix_ms=DG_GetTicksMs()-mix_begin;if(mix_ms>doom_sound_max_mix_ms)doom_sound_max_mix_ms=mix_ms;
        offset=0;pending=sizeof(pcm);
    }
}
static void cache(sfxinfo_t*sfx,int n){(void)sfx;(void)n;}
static snddevice_t devices[]={SNDDEVICE_SB};
sound_module_t DG_sound_module={devices,1,init,doom_sound_close,lump,doom_sound_pump,params,start,stop,playing,cache};
