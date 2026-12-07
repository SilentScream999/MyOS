/* Actual bounded allocator and WAD reader against a counted file backend. */
#define DOOM_RUNTIME_CUSTOM_SYSCALL
#include "user/doom/runtime.c"
#include "user/doom/wad.c"
extern long write(int,const void*,unsigned long);
extern void _Exit(int) __attribute__((noreturn));
#define CHECK(x) do{if(!(x)){write(2,"FAIL: " #x "\n",sizeof("FAIL: " #x "\n")-1);return 1;}}while(0)
static unsigned position[8],reads,services,closes;
static const unsigned length=6*WAD_BLOCK+123;
static int read_fail,partial;
void doom_platform_exit(int code){_Exit(code);}
void doom_io_service(void){++services;}
static unsigned value(unsigned fd,unsigned at){return (at+fd*17)%251;}
long doom_call(unsigned long n,unsigned long a,unsigned long b,unsigned long c,unsigned long d,unsigned long e){
    (void)d;(void)e;
    if(n==2){unsigned fd=!strcmp((char*)a,"a.wad")?3:!strcmp((char*)a,"b.wad")?4:0;position[fd]=0;return fd?fd:-1;}
    if(n==3){++closes;return 0;}
    if(n==8){long p=c==SEEK_SET?(long)b:c==SEEK_CUR?position[a]+(long)b:length+(long)b;if(p<0)return -1;return position[a]=p;}
    if(n==0){++reads;if(read_fail)return -1;unsigned take=c;if(take>length-position[a])take=length-position[a];if(partial&&take>1024)take=1024;
        unsigned char*out=(void*)b;for(unsigned i=0;i<take;++i)out[i]=value(a,position[a]+i);position[a]+=take;return take;}
    return -1;
}
int main(void){
    wad_file_t*a=stdc_wad_file.OpenFile("a.wad"),*b=stdc_wad_file.OpenFile("b.wad");CHECK(a&&b&&a->length==length);
    unsigned char bytes[256];unsigned before=reads;
    // Directory/texture-header access: 1000 independent small lump seeks in
    // one region must need one disk read, not 1000 reopens/read-aheads.
    for(unsigned i=0;i<1000;++i){unsigned at=i*16;CHECK(read_wad(a,at,bytes,12)==12);for(unsigned j=0;j<12;++j)CHECK(bytes[j]==value(3,at+j));}
    CHECK(reads-before==1&&doom_wad_hits>=999);
    CHECK(read_wad(b,0,bytes,12)==12&&bytes[0]==value(4,0));
    CHECK(read_wad(a,WAD_BLOCK-8,bytes,32)==32);for(unsigned j=0;j<32;++j)CHECK(bytes[j]==value(3,WAD_BLOCK-8+j));
    for(unsigned i=2;i<=4;++i)CHECK(read_wad(a,i*WAD_BLOCK,bytes,32)==32);
    before=reads;CHECK(read_wad(a,0,bytes,32)==32&&reads==before+1); // Bounded LRU eviction.
    CHECK(read_wad(a,length-4,bytes,32)==4);for(unsigned j=0;j<4;++j)CHECK(bytes[j]==value(3,length-4+j));
    before=reads;CHECK(!read_wad(a,length,bytes,32)&&reads==before);
    read_fail=1;CHECK(!read_wad(a,5*WAD_BLOCK,bytes,32));read_fail=0;partial=1;
    CHECK(read_wad(a,5*WAD_BLOCK,bytes,32)==32);for(unsigned j=0;j<32;++j)CHECK(bytes[j]==value(3,5*WAD_BLOCK+j));
    CHECK(services>=2*reads);close_wad(a);close_wad(b);CHECK(closes==2);
    static const char msg[]="PASS: 1000 WAD lump reads use one disk read; LRU, bounds, partial/error fills, independent files and audio service\n";
    write(1,msg,sizeof(msg)-1);return 0;
}
