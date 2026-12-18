// Single-threaded, process-private C runtime for libxml2.
#define memcpy browser_private_copy
#define memset browser_private_set
#include "user/native_memory.h"
#include "user/native_platform.h"
#include <stdarg.h>
#include <stddef.h>
static NativeHeap<8ull*1024*1024> parser_heap;
extern "C" {
int browser_errno;
void* malloc(size_t n){return parser_heap.allocate(n?n:1);}
void free(void* p){parser_heap.release(p);}
void* realloc(void* p,size_t n){
    if(!p)return malloc(n);
    if(!n){free(p);return nullptr;}
    auto size=((decltype(parser_heap)::Block*)p-1)->size;
    if(n<=size)return p;
    auto next=malloc(n);
    if(next){memcpy(next,p,size);free(p);}
    return next;
}
char* strncpy(char* out,const char* in,size_t n){
    size_t i=0;
    for(;i<n&&in[i];++i)out[i]=in[i];
    while(i<n)out[i++]=0;
    return out;
}
int64_t wyzar_tls_time(int64_t*);
int64_t time(int64_t* out){return wyzar_tls_time(out);}
int getentropy(void* data,size_t n){
    if(n<=256&&native_secure_random(data,n)==(int)n)return 0;
    // libxml2 uses this for dictionary randomization only. ENOSYS selects
    // its internal noncryptographic fallback. TLS has its own entropy checks.
    browser_errno=38;
    return -1;
}
int wyzar_tls_vsnprintf(char*,size_t,const char*,va_list);
int vsnprintf(char* out,size_t n,const char* fmt,va_list args){
    return wyzar_tls_vsnprintf(out,n,fmt,args);
}
void* stderr;
int vfprintf(void*,const char*,va_list){return -1;}
}
