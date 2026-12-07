/* Simulated slow storage + the real runtime and mixer, with a timed PCM queue. */
#define DOOM_RUNTIME_CUSTOM_SYSCALL
#include "user/doom/runtime.c"
#include "user/doom/sound.c"
#include "doom_music_stub.h"
extern void _Exit(int) __attribute__((noreturn));
extern long write(int,const void*,unsigned long);
#define CHECK(x) do{if(!(x)){write(2,"FAIL: " #x "\n",sizeof("FAIL: " #x "\n")-1);return 1;}}while(0)
static uint32_t tick_ms;
static unsigned file_position,queue_bytes,service_calls;
static int dma_running,dma_fault,service_enabled;
static unsigned char sample[104],destination[65536];
uint32_t DG_GetTicksMs(void){return tick_ms;}
void doom_platform_exit(int code){_Exit(code);}
void doom_io_service(void){if(service_enabled){++service_calls;doom_sound_pump();}}
static void elapsed(unsigned ms){
    tick_ms+=ms;
    if(dma_running){unsigned consumed=48000*4*ms/1000;
        if(consumed>=queue_bytes){queue_bytes=0;dma_running=0;dma_fault=1;}
        else queue_bytes-=consumed;}
}
long doom_call(unsigned long n,unsigned long a,unsigned long b,unsigned long c,unsigned long d,unsigned long e){
    (void)d;(void)e;
    if(n==2){file_position=0;return 3;}
    if(n==3||n==74||n==138)return 0;
    if(n==8)return file_position;
    if(n==35){elapsed(a);return 0;}
    if(n==0){
        unsigned bytes=c;if(bytes>sizeof(destination)-file_position)bytes=sizeof(destination)-file_position;
        unsigned char*out=(unsigned char*)b;
        for(unsigned i=0;i<bytes;++i)out[i]=(file_position+i)%251;
        file_position+=bytes;elapsed(20);return bytes;
    }
    if(n!=224)return -1;
    if(a==6)return 70;
    if(a==7){queue_bytes=0;dma_running=dma_fault=0;return 48000;}
    if(a==10){dma_running=0;queue_bytes=0;return 0;}
    if(dma_fault)return -1;
    if(a==13){queue_bytes+=c;return c;}
    if(a==15){if(b)dma_running=1;return queue_bytes;}
    return -1;
}
int W_CheckNumForName(char*name){(void)name;return 0;}
int W_LumpLength(unsigned lump){(void)lump;return sizeof(sample);}
void*W_CacheLumpNum(int lump,int tag){(void)lump;(void)tag;return sample;}
static int play_then_read(void){
    if(!DG_sound_module.Init(1))return 0;
    sfxinfo_t effect={0};strcpy(effect.name,"pistol");effect.lumpnum=0;
    if(DG_sound_module.StartSound(&effect,0,100,127)!=0)return 0;
    doom_sound_pump();if(!dma_running)return 0;
    FILE*f=fopen("texture.lmp","rb");if(!f)return 0;
    int okay=fread(destination,1,sizeof(destination),f)==sizeof(destination);
    fclose(f);return okay;
}
int main(void){
    sample[0]=3;sample[2]=0x22;sample[3]=0x56;sample[4]=96;memset(sample+8,200,96);
    // Control: a 320 ms read sequence exhausts the 85 ms queue without service.
    CHECK(play_then_read());CHECK(dma_fault);doom_sound_pump();CHECK(!opened);
    // The same storage/PCM timings remain continuous with service between reads.
    service_enabled=1;CHECK(play_then_read());
    CHECK(!dma_fault&&dma_running&&opened&&service_calls>=16);
    for(unsigned i=0;i<sizeof(destination);++i)CHECK(destination[i]==i%251);
    CHECK(doom_sound_recoveries==0);doom_sound_close();
    const char message[]="PASS: slow WAD reads underrun the control but keep PCM continuous with IO service\n";
    write(1,message,sizeof(message)-1);return 0;
}
