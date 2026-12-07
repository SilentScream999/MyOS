/* Real PCM mixer with timed synthesis and a simulated DMA consumer. */
#include "user/doom/sound.c"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL: %s\n",#x);return 1;}}while(0)
unsigned doom_music_notes,doom_music_peak;
static uint32_t clock_ms;
static unsigned queue_bytes,samples;
static int running,fault,music_enabled;
static unsigned char effect[104];
static void elapsed(unsigned ms){clock_ms+=ms;if(running){unsigned n=192*ms;if(n>=queue_bytes){queue_bytes=0;running=0;fault=1;}else queue_bytes-=n;}}
uint32_t DG_GetTicksMs(void){return clock_ms;}
int doom_music_active(void){return music_enabled;}
const char*doom_music_backend(void){return "test synthesis";}
void doom_music_sample(int rate,int*l,int*r){(void)rate;*l=*r=200;
    /* A cold synthesis batch costs 35 ms, then steady batches cost 2 ms. */
    if(!(samples++%1024))elapsed(samples==1?35:2);
}
long doom_call(unsigned long n,unsigned long a,unsigned long b,unsigned long c,unsigned long d,unsigned long e){
    (void)d;(void)e;if(n==138||n==35)return 0;if(n!=224)return -1;
    if(a==6)return 70;if(a==7){queue_bytes=0;running=fault=0;return 48000;}
    if(a==10){running=0;queue_bytes=0;return 0;}if(fault)return -1;
    if(a==13){queue_bytes+=c;return c;}if(a==15){if(b)running=1;return queue_bytes;}return -1;
}
int W_CheckNumForName(char*n){(void)n;return 0;}
int W_LumpLength(unsigned n){(void)n;return sizeof(effect);}
void*W_CacheLumpNum(int n,int tag){(void)n;(void)tag;return effect;}
static int start_case(int adaptive){
    doom_sound_close();clock_ms=samples=doom_sound_max_mix_ms=0;music_enabled=adaptive;
    if(!init(1))return 0;sfxinfo_t s={0};s.lumpnum=0;if(start(&s,0,100,127)<0)return 0;
    for(unsigned i=0;i<4&&!running;++i)doom_sound_pump();return running;
}
int main(void){
    effect[0]=3;effect[2]=0x22;effect[3]=0x56;effect[4]=96;memset(effect+8,200,96);
    CHECK(start_case(0));elapsed(160);CHECK(fault);
    CHECK(start_case(1));CHECK(doom_sound_max_mix_ms==35);elapsed(160);doom_sound_pump();CHECK(!fault&&running);
    doom_sound_close();puts("PASS: synthesis-aware queue survives a frame stall that underruns the fixed queue");return 0;
}
