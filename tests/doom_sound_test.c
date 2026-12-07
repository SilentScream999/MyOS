#include "user/doom/sound.c"
#include "doom_music_stub.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL: %s\n",#x);return 1;}}while(0)
static unsigned char sample[8+96];
static unsigned queued,peak,closes;
static int available=1;
static int busy_write=1,busy_start=1,busy_close=1;
static unsigned busy_open=2,open_calls,status_writes;
static char last_status[512];
static int write_error;
static uint32_t tick;
uint32_t DG_GetTicksMs(void){return tick;}
long doom_call(unsigned long n,unsigned long action,unsigned long arg,unsigned long bytes,unsigned long d,unsigned long e){
    (void)d;(void)e;if(n==35)return 0;
    if(n==138){++status_writes;CHECK(!strcmp((const char*)action,"/home/doom/audio-status.txt"));CHECK(bytes<sizeof(last_status));memcpy(last_status,(const void*)arg,bytes);last_status[bytes]=0;return 0;}
    if(n!=224)return -1;
    if(action==6)return 70;
    if(action==7){++open_calls;if(busy_open){--busy_open;return -2;}return available?48000:-2;}
    if(action==10){if(busy_close){busy_close=0;return -2;}++closes;return 0;}
    if(action==15){if(arg&&busy_start){busy_start=0;return -2;}return queued;}
    if(action==13){if(write_error)return write_error;if(busy_write){busy_write=0;return -2;}const int16_t*p=(const int16_t*)arg;for(unsigned i=0;i<bytes/2;++i){unsigned v=abs(p[i]);if(v>peak)peak=v;}queued+=bytes;return bytes;}
    return -1;
}
void doom_log(const char*s){(void)s;}
int W_CheckNumForName(char*n){return !strcmp(n,"dspistol")?0:-1;}
int W_LumpLength(unsigned int lump){(void)lump;return sizeof(sample);}
void *W_CacheLumpNum(int lump,int tag){(void)lump;(void)tag;return sample;}
int main(void){
    sample[0]=3;sample[2]=0x22;sample[3]=0x56;sample[4]=96;
    memset(sample+8,200,96);
    CHECK(DG_sound_module.Init(1));
    CHECK(open_calls==3&&!doom_sound_notice());CHECK(strstr(last_status,"Stage: opened"));
    doom_sound_pump();tick+=10000;doom_sound_pump();
    CHECK(opened&&!armed&&!pending&&!queued&&busy_start==1);
    sfxinfo_t effect={0};strcpy(effect.name,"pistol");effect.lumpnum=0;
    CHECK(DG_sound_module.GetSfxLumpNum(&effect)==0);
    CHECK(DG_sound_module.StartSound(&effect,0,100,127)==0);
    doom_sound_pump();CHECK(opened&&pending);doom_sound_pump();CHECK(opened);doom_sound_pump();CHECK(peak>100);CHECK(queued>=48000*4/12);
    CHECK(!DG_sound_module.SoundIsPlaying(0));
    sample[0]=2;CHECK(DG_sound_module.StartSound(&effect,0,100,127)==-1);
    sample[0]=3;sample[4]=255;CHECK(DG_sound_module.StartSound(&effect,0,100,127)==-1);
    queued=0;write_error=-1;tick+=137;doom_sound_pump();CHECK(!opened&&closes==1);
    CHECK(doom_sound_max_gap_ms==137&&strstr(last_status,"Longest service gap ms: 137"));
    CHECK(doom_sound_notice()&&strstr(last_status,"Stage: write failed")&&strstr(last_status,"Result: -1"));
    sample[4]=96;unsigned old_opens=open_calls;
    CHECK(DG_sound_module.StartSound(&effect,0,100,127)==-1&&open_calls==old_opens);
    tick+=1001;write_error=0;
    CHECK(DG_sound_module.StartSound(&effect,0,100,127)==0);
    CHECK(opened&&armed&&!doom_sound_notice()&&doom_sound_recoveries==1);
    CHECK(strstr(last_status,"Stage: reopened")&&strstr(last_status,"Last failure: write failed (-1)"));
    doom_sound_pump();CHECK(queued>=48000*4/12);
    queued=0;write_error=-1;doom_sound_pump();CHECK(!opened&&closes==2);
    available=0;old_opens=open_calls;
    for(unsigned i=0;i<3;++i){tick+=1001;CHECK(DG_sound_module.StartSound(&effect,0,100,127)==-1);}
    CHECK(open_calls-old_opens==3&&!retry_left);
    tick+=10000;CHECK(DG_sound_module.StartSound(&effect,0,100,127)==-1&&open_calls-old_opens==3);
    available=0;unsigned before=open_calls;CHECK(!DG_sound_module.Init(1));CHECK(open_calls-before==16);
    CHECK(closes==2&&doom_sound_notice()&&strstr(last_status,"Stage: open failed"));CHECK(status_writes==8);
    puts("PASS: Doom DMX decoding, mixed PCM, bounded queue, malformed samples and busy output");return 0;
}
