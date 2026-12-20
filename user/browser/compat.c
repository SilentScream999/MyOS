// Additional libc and Itanium C++ ABI entry points used by native ports.
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include "user/native_platform.h"

char* strcpy(char* dst,const char* s){return memcpy(dst,s,strlen(s)+1);}
char* strcat(char* dst,const char* s){strcpy(dst+strlen(dst),s);return dst;}
char* getenv(const char* key){return NULL;}
char* strerror(int n){
    switch(n){
    case 0:return "Success";
    case EAGAIN:return "Resource temporarily unavailable";
    case ENOMEM:return "Out of memory";
    case EINVAL:return "Invalid argument";
    case EBUSY:return "Resource busy";
    case EPERM:return "Operation not permitted";
    default:return "System error";
    }
}
static int digit(unsigned char ch){
    if(ch>='0'&&ch<='9')return ch-'0';
    if(ch>='a'&&ch<='z')return ch-'a'+10;
    if(ch>='A'&&ch<='Z')return ch-'A'+10;
    return 36;
}
static unsigned long integer(const char* start,char** end,int base,int sign){
    const char* s=start;
    if(end)*end=(char*)start;
    if(base<0||base==1||base>36){errno=EINVAL;return 0;}
    while(*s==' '||(*s>=9&&*s<=13))++s;
    int minus=*s=='-';
    if(minus||*s=='+')++s;
    if((!base||base==16)&&*s=='0'&&(s[1]=='x'||s[1]=='X')&&digit(s[2])<16){
        base=16;s+=2;
    }
    if(!base)base=*s=='0'?8:10;
    unsigned long limit=sign?(unsigned long)LONG_MAX+minus:ULONG_MAX;
    unsigned long n=0;
    int overflow=0;
    const char* first=s;
    while(digit(*s)<base){
        unsigned d=digit(*s++);
        if(n>(limit-d)/base)overflow=1;
        else n=n*base+d;
    }
    if(end&&s!=first)*end=(char*)s;
    if(overflow){errno=ERANGE;return sign&&minus?0ul-limit:limit;}
    return minus?0ul-n:n;
}
long strtol(const char* s,char** e,int b){return (long)integer(s,e,b,1);}
unsigned long strtoul(const char* s,char** e,int b){return integer(s,e,b,0);}
_Static_assert(sizeof(long)==sizeof(long long),"Native browser integers are 64-bit");
long long strtoll(const char* s,char** e,int b){return strtol(s,e,b);}
unsigned long long strtoull(const char* s,char** e,int b){return strtoul(s,e,b);}
long long llabs(long long n){return (long long)(n<0?0ull-(unsigned long long)n:(unsigned long long)n);}
int __xpg_strerror_r(int code,char* out,size_t cap){
    if(!out||!cap)return ERANGE;
    const char* text=strerror(code);size_t n=strlen(text);
    if(n>=cap){memcpy(out,text,cap-1);out[cap-1]=0;return ERANGE;}
    memcpy(out,text,n+1);return 0;
}
int atoi(const char* text){return (int)strtol(text,NULL,10);}
// The browser runtime uses the C locale.
static unsigned ascii_lower(unsigned ch){return ch>='A'&&ch<='Z'?ch+32:ch;}
int strncasecmp(const char* a,const char* b,size_t length){
    for(size_t i=0;i<length;++i){
        int left=ascii_lower((unsigned char)a[i]),right=ascii_lower((unsigned char)b[i]);
        if(left!=right||!left)return left-right;
    }
    return 0;
}
void* memmem(const void* haystack,size_t size,const void* needle,size_t n){
    if(!n)return (void*)haystack;
    if(n>size)return NULL;
    const unsigned char* bytes=haystack;
    for(size_t i=0;i<=size-n;++i)
        if(bytes[i]==*(const unsigned char*)needle&&!memcmp(bytes+i,needle,n))
            return (void*)(bytes+i);
    return NULL;
}
float floorf(float f){if(!(f>-8388608.f&&f<8388608.f)||f==0)return f;int n=(int)f;return n-(n>f);}
float ceilf(float f){return -floorf(-f);}
int fprintf(FILE* f,const char* fmt,...){
    char buf[512];
    va_list args;
    va_start(args,fmt);
    int n=vsnprintf(buf,sizeof(buf),fmt,args);
    va_end(args);
    if(n<=0)return n;
    return native_platform_call(1,2,(uintptr_t)buf,n>=sizeof(buf)?sizeof(buf)-1:n);
}

typedef void (*Finalizer)(void*);
static struct {Finalizer fn;void* arg;void* dso;void (*plain)(void);} exits[128];
static unsigned exit_count;
void* __dso_handle=&__dso_handle;
int __cxa_atexit(Finalizer fn,void* arg,void* dso){
    if(exit_count==128)return -1;
    exits[exit_count].fn=fn;exits[exit_count].arg=arg;
    exits[exit_count++].dso=dso;return 0;
}
int atexit(void (*callback)(void)){
    if(exit_count==128)return -1;
    exits[exit_count++].plain=callback;
    return 0;
}
void __cxa_finalize(void* dso){
    // Clear before invoking. A handler can register another exit handler
    // which must run before any older pending handlers.
    unsigned i=exit_count;
    while(i){
        --i;
        if(dso&&exits[i].dso!=dso)continue;
        Finalizer fn=exits[i].fn;
        void (*plain)(void)=exits[i].plain;
        if(!fn&&!plain)continue;
        exits[i].fn=NULL;exits[i].plain=NULL;
        if(fn)fn(exits[i].arg);else plain();
        i=exit_count;
    }
}
// Low byte is the ABI completion flag. A suspended initializer owns the
// remaining bits until it publishes completion or abandons initialization.
int __cxa_guard_acquire(uint64_t* guard){
    while(*guard&& !(*guard&1)){
        if((*guard>>8)==pthread_self())abort();
        sched_yield();
    }
    if(*guard&1)return 0;
    *guard=pthread_self()<<8;return 1;
}
void __cxa_guard_release(uint64_t* guard){__atomic_store_n(guard,1,__ATOMIC_RELEASE);}
void __cxa_guard_abort(uint64_t* guard){*guard=0;}
extern void (*__init_array_start[])(void),(*__init_array_end[])(void);
extern void glib_init(void);
extern void browser_thread_cleanup(void);
extern void browser_dispatch_shutdown(void);
void browser_runtime_init(void){
    // Match GLib's core initialization order before any application
    // constructor can intern a string or allocate a GError.
    glib_init();
    for(void (**it)(void)=__init_array_start;it<__init_array_end;++it)(*it)();
}
void browser_runtime_shutdown(void){
    browser_dispatch_shutdown();
    browser_thread_cleanup();
    __cxa_finalize(NULL);
}
void _exit(int status){
    native_platform_call(60,status,0,0);
    for(;;){}
}
void exit(int status){
    browser_runtime_shutdown();
    _exit(status);
    for(;;){}
}
