/* Compiled with private symbol names so sanitizer's host libc stays intact. */
#include "user/doom/runtime.c"
extern void _Exit(int) __attribute__((noreturn));
extern long write(int,const void*,unsigned long);
void doom_platform_exit(int code){_Exit(code);}
static unsigned io_service_calls;
void doom_io_service(void){++io_service_calls;}
#define CHECK(x) do{if(!(x)){write(2,"FAIL: " #x "\n",sizeof("FAIL: " #x "\n")-1);return 1;}}while(0)
int main(void){
    CHECK(!malloc((size_t)-1));CHECK(!calloc((size_t)-1,2));
    void*a=malloc(1024),*b=malloc(2048),*c=malloc(4096);CHECK(a&&b&&c);
    CHECK(!((uintptr_t)a&15));memset(b,0x5a,2048);free(a);a=malloc(512);CHECK(a);
    void*d=realloc(b,8192);CHECK(d);for(unsigned i=0;i<2048;++i)CHECK(((unsigned char*)d)[i]==0x5a);
    free(a);free(c);free(d);a=malloc(23*1024*1024);CHECK(a);free(a);
    char buf[64];CHECK(snprintf(buf,sizeof(buf),"%08x %d %.4s %zu",0x123,-7,"abcdef",(size_t)42)==19);
    CHECK(!strcmp(buf,"00000123 -7 abcd 42"));
    snprintf(buf,sizeof(buf),"STCFN%.3d",33);CHECK(!strcmp(buf,"STCFN033"));
    char tiny[4];CHECK(snprintf(tiny,sizeof(tiny),"abcdef")==6);CHECK(!strcmp(tiny,"abc"));
    int v;CHECK(sscanf("0x7f"," 0x%x",&v)==1&&v==127);CHECK(sscanf("-31","%i",&v)==1&&v==-31);
    char overlap[]="abcdef";memmove(overlap+1,overlap,5);CHECK(!memcmp(overlap,"aabcde",6));
    FILE*f=fopen(".storage-test/doom-runtime-fixture","wb");CHECK(f);
    for(unsigned i=0;i<9001;++i)CHECK(fputc(i%251,f)!=EOF);
    CHECK(ftell(f)==9001);CHECK(fclose(f)==0);
    f=fopen(".storage-test/doom-runtime-fixture","rb");CHECK(f);CHECK(fgetc(f)==0);CHECK(ftell(f)==1);
    unsigned cached_services=io_service_calls;
    for(unsigned i=1;i<128;++i){CHECK(!fseek(f,i*3,SEEK_SET));CHECK(fgetc(f)==(int)(i*3%251));}
    CHECK(io_service_calls==cached_services);
    CHECK(!fseek(f,-1,SEEK_END));CHECK(fgetc(f)==9000%251);CHECK(fgetc(f)==EOF);CHECK(feof(f));
    CHECK(!fseek(f,4093,SEEK_SET));CHECK(!feof(f));unsigned char bytes[16];CHECK(fread(bytes,2,8,f)==8);
    for(unsigned i=0;i<16;++i)CHECK(bytes[i]==(4093+i)%251);CHECK(ftell(f)==4109);
    CHECK(!fseek(f,-2,SEEK_CUR));CHECK(fgetc(f)==4107%251);CHECK(!fclose(f));
    f=fopen(".storage-test/doom-runtime-fixture","rb");CHECK(f);unsigned before=io_service_calls;
    unsigned char large[9001];CHECK(fread(large,1,sizeof(large),f)==sizeof(large));
    CHECK(io_service_calls-before>=3);for(unsigned i=0;i<sizeof(large);++i)CHECK(large[i]==i%251);
    CHECK(!fclose(f));CHECK(!remove(".storage-test/doom-runtime-fixture"));
    const char msg[]="PASS: Doom arena, formatting, buffered file IO and seek/EOF\n";
    write(1,msg,sizeof(msg)-1);return 0;
}
