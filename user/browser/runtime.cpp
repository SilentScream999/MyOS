// Private C runtime shared by cooperative workers. Allocation never yields
// to another worker. mbedTLS keeps its own zeroizing allocation hooks.
#define memcpy browser_private_copy
#define memset browser_private_set
#include "user/native_memory.h"
#include "user/native_platform.h"
#include <stdarg.h>
#include <stddef.h>
#undef memcpy
#undef memset
// GUI applications provide strong versions via native_ui.h.
extern "C" void* memcpy(void*,const void*,size_t) __attribute__((weak,alias("browser_private_copy")));
extern "C" void* memset(void*,int,size_t) __attribute__((weak,alias("browser_private_set")));
static NativeHeap<8ull*1024*1024> parser_heap;
extern "C" {
int* __errno_location();
void* malloc(size_t n){return parser_heap.allocate(n?n:1);}
void free(void* p){parser_heap.release(p);}
void* calloc(size_t n,size_t size){
    if(size&&n>SIZE_MAX/size)return nullptr;
    auto p=malloc(n*size);
    if(p)memset(p,0,n*size);
    return p;
}
double fabs(double x){return __builtin_fabs(x);}
int abs(int x){return x<0?-x:x;}
char* strrchr(const char* s,int c){
    const char* last=nullptr;
    do{if(*s==(char)c)last=s;}while(*s++);
    return (char*)last;
}
size_t strspn(const char* s,const char* chars){
    size_t n=0;
    while(s[n]){const char* p=chars;while(*p&&*p!=s[n])++p;if(!*p)break;++n;}
    return n;
}
size_t strcspn(const char* s,const char* chars){
    size_t n=0;
    while(s[n]){for(const char* p=chars;*p;++p)if(*p==s[n])return n;++n;}
    return n;
}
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
    *__errno_location()=38;
    return -1;
}
int wyzar_tls_vsnprintf(char*,size_t,const char*,va_list);
int vsnprintf(char* out,size_t n,const char* fmt,va_list args){
    return wyzar_tls_vsnprintf(out,n,fmt,args);
}
void* stderr;
int vfprintf(void*,const char*,va_list){return -1;}
int snprintf(char* out,size_t n,const char* fmt,...){
    va_list args;va_start(args,fmt);
    int r=vsnprintf(out,n,fmt,args);va_end(args);return r;
}
}

extern "C" [[noreturn]] void abort();
void* operator new(size_t n){if(auto p=malloc(n))return p;abort();}
void* operator new[](size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{free(p);}
void operator delete[](void* p) noexcept{free(p);}
void operator delete(void* p,size_t) noexcept{free(p);}
void operator delete[](void* p,size_t) noexcept{free(p);}
namespace std {
[[noreturn]] void __throw_bad_alloc(){abort();}
[[noreturn]] void __throw_bad_array_new_length(){abort();}
[[noreturn]] void __throw_length_error(const char*){abort();}
[[noreturn]] void __throw_logic_error(const char*){abort();}
[[noreturn]] void __throw_out_of_range_fmt(const char*,...){abort();}
}
