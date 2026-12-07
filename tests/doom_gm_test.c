/* Sampled MIDI integration with the actual bounded userspace allocator. */
#define DOOM_RUNTIME_CUSTOM_SYSCALL
#include "user/doom/runtime.c"
#include "user/doom/gm.c"
#include "user/doom/music.c"
extern int open(const char*,int,...),close(int);
extern long read(int,void*,unsigned long),write(int,const void*,unsigned long),lseek(int,long,int);
extern void _Exit(int) __attribute__((noreturn));
extern double pow(double,double),exp(double),log(double),tan(double);
#define CHECK(x) do{if(!(x)){write(2,"FAIL " #x "\n",sizeof("FAIL " #x "\n")-1);return 1;}}while(0)
static const char*font_path;
static unsigned io_services;
static unsigned char instruments[8+175*36];
void doom_platform_exit(int code){_Exit(code);}
void doom_io_service(void){++io_services;}
void doom_sound_pump(void){}
int doom_sound_music_open(void){return 1;}
void doom_sound_report_backend(void){}
int W_CheckNumForName(char*n){return !strcmp(n,"GENMIDI")?0:-1;}
int W_LumpLength(unsigned n){(void)n;return sizeof(instruments);}
void*W_CacheLumpNum(int n,int tag){(void)n;(void)tag;return instruments;}
long doom_call(unsigned long n,unsigned long a,unsigned long b,unsigned long c,unsigned long d,unsigned long e){
    (void)d;(void)e;if(n==2)return open(!strcmp((char*)a,"/share/doom/TimGM6mb.sf2")?font_path:(char*)a,b,c);
    if(n==0)return read(a,(void*)b,c);if(n==3)return close(a);if(n==8)return lseek(a,b,c);if(n==1)return write(a,(void*)b,c);return -1;
}
static int near(double a,double b,double tolerance){double delta=a-b;if(delta<0)delta=-delta;double scale=b<0?-b:b;return delta<=tolerance*(scale+1e-30);}
int main(int argc,char**argv){
    CHECK(argc==2);font_path=argv[1];
    for(int i=-500;i<=500;++i){double x=i*.1;CHECK(near(gm_exp(x),exp(x),1e-11));CHECK(near(gm_pow(2,x),pow(2,x),1e-11));}
    for(int i=1;i<1000;++i){double x=i/1000.;CHECK(near(gm_log(x),log(x),1e-10));CHECK(near(gm_tan(x*1.569),tan(x*1.569),1e-7));CHECK(near(gm_sqrt(x)*gm_sqrt(x),x,3e-7));}
    // Model the existing 6 MiB Doom zone and 2 MiB of other allocations. The
    // real font, voices and sequencer must fit without enlarging the 24 MiB arena.
    void*zone=malloc(6*1024*1024),*other=malloc(2*1024*1024);CHECK(zone&&other);
    memcpy(instruments,"#OPL_II#",8);CHECK(music_init()&&gm_loaded&&io_services>100);
    for(int p=0;p<128;++p)CHECK(tsf_get_presetindex(synth,0,p)>=0);
    CHECK(tsf_get_presetindex(synth,128,0)>=0);
    unsigned char mus[]={ 'M','U','S',26,13,0,16,0,1,0,0,0,0,0,0,0,
        0x40,0,30,0x90,0xbc,100,0x81,12,0x80,60,1,0x60,0 };
    void*h=register_song(mus,sizeof(mus));CHECK(h);play_song(h,0);
    event(&(Event){.type=0xb0,.ch=0,.a=10,.b=0});
    unsigned lp=0,rp=0;for(int i=0;i<12000;++i){int l,r;doom_music_sample(48000,&l,&r);if((unsigned)abs(l)>lp)lp=abs(l);if((unsigned)abs(r)>rp)rp=abs(r);}
    CHECK(lp>500&&rp<lp/100&&doom_music_notes==1);
    uint64_t pos=frame;pause_song();int l,r;doom_music_sample(48000,&l,&r);CHECK(!l&&!r&&frame==pos);resume_song();
    set_volume(0);doom_music_sample(48000,&l,&r);CHECK(!l&&!r);set_volume(100);
    unregister_song(h);CHECK(!is_playing());
    doom_gm_reset(48000);doom_gm_event(0x90,9,35,127);short pcm[2048];doom_gm_render(pcm,1024);unsigned peak=0;
    for(unsigned i=0;i<2048;++i)if((unsigned)abs(pcm[i])>peak)peak=abs(pcm[i]);CHECK(peak>500);
    shutdown_music();free(zone);free(other);
    static const char message[]="PASS: sampled GM guitars/drums, controls, libm accuracy and 24 MiB heap budget\n";
    write(1,message,sizeof(message)-1);return 0;
}
