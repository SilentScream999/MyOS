// Private runtime symbols are renamed by the host runner, as in Doom tests.
#define DOOM_RUNTIME_CUSTOM_SYSCALL
#define DOOM_HEAP_DYNAMIC
#define DOOM_HEAP_BYTES (4*1024*1024)
#include "user/doom/runtime.c"
extern long write(int,const void*,unsigned long);
extern void _Exit(int) __attribute__((noreturn));
void doom_platform_exit(int code){_Exit(code);}
void doom_io_service(void){}
_Alignas(4096) static unsigned char arena[DOOM_HEAP_BYTES];
static size_t committed,calls;
static int refuse;
long doom_call(unsigned long n,unsigned long bytes,unsigned long b,unsigned long c,unsigned long d,unsigned long e){
    if(n!=238||b||c||d||e||refuse||bytes>sizeof(arena)-committed)return -1;
    void*result=arena+committed;committed+=bytes;++calls;return (long)result;
}
#define CHECK(x) do{if(!(x)){write(2,"FAIL: " #x "\n",sizeof("FAIL: " #x "\n")-1);return 1;}}while(0)
int main(void){
    CHECK(!blocks&&!heap_committed&&!committed&&!calls);
    CHECK(!malloc((size_t)-1)&&!calls);
    unsigned char*a=malloc(1024),*b=malloc(2048);CHECK(a&&b&&calls==1&&committed==65536);
    memset(a,0x34,1024);memset(b,0x67,2048);
    unsigned char*c=realloc(a,200000);CHECK(c);
    for(unsigned i=0;i<1024;++i)CHECK(c[i]==0x34);
    for(unsigned i=0;i<2048;++i)CHECK(b[i]==0x67);
    free(c);free(b);
    size_t before=calls;
    a=malloc(200000);CHECK(a&&calls==before);free(a);
    // Extend a free tail by the deficit, allowing the full bounded arena.
    a=malloc(DOOM_HEAP_BYTES-32);CHECK(a&&heap_committed==DOOM_HEAP_BYTES);
    CHECK(!malloc(1));free(a);
    a=malloc(512);CHECK(a);refuse=1;
    // Exhaustion leaves every old allocation intact.
    memset(a,0x51,512);CHECK(!realloc(a,DOOM_HEAP_BYTES-32));
    for(unsigned i=0;i<512;++i)CHECK(a[i]==0x51);
    free(a);
    const char message[]="PASS: lazy runtime launch, 64 KiB growth, coalescing, realloc preservation and bounded exhaustion\n";
    write(1,message,sizeof(message)-1);return 0;
}
