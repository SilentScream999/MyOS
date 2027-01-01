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
#ifdef WYZAR_WEBCORE_DOCUMENT
#include "webcore/DocumentHeap.h"
static DocumentHeap parser_heap;
extern "C" size_t wyzarHeapBytes(){return parser_heap.committed;}
#else
static NativeHeap<8ull*1024*1024> parser_heap;
#endif
extern "C" {
int* __errno_location();
void* malloc(size_t n){
#ifdef WYZAR_WEBCORE_DOCUMENT
    return parser_heap.allocateObject(n?n:1);
#else
    return parser_heap.allocate(n?n:1);
#endif
}
void free(void* p){parser_heap.release(p);}
size_t malloc_usable_size(void* p){
#ifdef WYZAR_WEBCORE_DOCUMENT
    return p?parser_heap.usable(p):0;
#else
    return p?((decltype(parser_heap)::Block*)p-1)->size:0;
#endif
}
// Split an ordinary allocation at an aligned payload boundary. The aligned
// block still has a real NativeHeap header so free and realloc work unchanged.
int posix_memalign(void** out,size_t alignment,size_t n){
    if(alignment<sizeof(void*)||(alignment&(alignment-1)))return 22;
    using Block=decltype(parser_heap)::Block;
    if(alignment<=alignof(Block)){
        void* p=malloc(n);
        if(!p)return 12;
        *out=p;
        return 0;
    }
#ifdef WYZAR_WEBCORE_DOCUMENT
    if(n==DocumentHeap::cellBytes && alignment==n){
        if(auto* ptr=parser_heap.allocateCell()){
            *out=ptr;
            return 0;
        }
        // A smaller free interval may still satisfy one aligned request.
    }
#endif
    if(!n)n=1;
    if(n>SIZE_MAX-alignment-sizeof(Block))return 12;
    // This path needs a real header immediately before the payload.
    void* raw=parser_heap.allocate(n+alignment+sizeof(Block));
    if(!raw)return 12;
    auto* original=(Block*)raw-1;
    uintptr_t addr=((uintptr_t)raw+sizeof(Block)+alignment-1)&~(alignment-1);
    auto* aligned=(Block*)addr-1;
#ifdef WYZAR_WEBCORE_DOCUMENT
    DocumentHeap::split(original,aligned,addr-(uintptr_t)raw-sizeof(Block));
    parser_heap.trim(aligned,n);
#else
    aligned->size=original->size-(addr-(uintptr_t)raw);
    aligned->next=original->next;
    aligned->free=false;
    original->next=aligned;
    original->size=addr-(uintptr_t)raw-sizeof(Block);
#endif
    free(raw);
    *out=(void*)addr;
    return 0;
}
void* aligned_alloc(size_t alignment,size_t n){
    void* p=nullptr;
    int err=posix_memalign(&p,alignment,n);
    if(err)*__errno_location()=err;
    return p;
}
void* memrchr(const void* data,int c,size_t n){
    auto bytes=static_cast<const unsigned char*>(data);
    while(n)if(bytes[--n]==(unsigned char)c)return (void*)(bytes+n);
    return nullptr;
}
void* calloc(size_t n,size_t size){
    if(size&&n>SIZE_MAX/size)return nullptr;
    auto p=malloc(n*size);
    if(p)memset(p,0,n*size);
    return p;
}
double fabs(double x){return __builtin_fabs(x);}
int abs(int x){return x<0?-x:x;}
size_t strnlen(const char* s,size_t max){
    size_t n=0;
    while(n<max&&s[n])++n;
    return n;
}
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
    auto size=malloc_usable_size(p);
#ifdef WYZAR_WEBCORE_DOCUMENT
    if(parser_heap.fixedSize(p)){
        if(n<=size)return p;
    }else if(parser_heap.resize(static_cast<DocumentHeap::Block*>(p)-1,n))return p;
#else
    if(n<=size)return p;
#endif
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
[[noreturn]] void __glibcxx_assert_fail(const char*,int,const char*,const char*) noexcept{abort();}
[[noreturn]] void __throw_bad_function_call(){abort();}
[[noreturn]] void __throw_bad_alloc(){abort();}
[[noreturn]] void __throw_bad_array_new_length(){abort();}
[[noreturn]] void __throw_length_error(const char*){abort();}
[[noreturn]] void __throw_logic_error(const char*){abort();}
[[noreturn]] void __throw_out_of_range_fmt(const char*,...){abort();}
}
extern "C" [[noreturn]] void __cxa_pure_virtual(){abort();}
