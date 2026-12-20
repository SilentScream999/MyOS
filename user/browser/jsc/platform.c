// Process-local services for the static C-loop content process and test fixture.
// No filesystem, plugins, signal delivery, or external bytecode cache.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <link.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "user/native_platform.h"
#include "src/core/vm_abi.h"

int getpid(void){return native_platform_call(39,0,0,0);}
int bcmp(const void* a,const void* b,size_t n){return memcmp(a,b,n);}
char* strncat(char* s,const char* other,size_t n){
    size_t end=strlen(s),count=strnlen(other,n);
    memcpy(s+end,other,count);s[end+count]=0;return s;
}
char* strerror_r(int code,char* buf,size_t n){
    const char* message=strerror(code);
    if(!n)return (char*)message;
    size_t len=strnlen(message,n-1);
    memcpy(buf,message,len);buf[len]=0;return buf;
}
div_t div(int a,int b){return (div_t){a/b,a%b};}
float expf(float f){extern double exp(double);return (float)exp(f);}
float tanhf(float f){extern double tanh(double);return (float)tanh(f);}
// Web IDL integer clamping uses ties-to-even regardless of the active
// rounding mode. Values at or above 2^52 have no fractional bits.
double roundeven(double value){
    if(!(fabs(value)<0x1p52))return value;
    double whole=trunc(value);
    double fraction=fabs(value-whole);
    if(fraction>0.5||(fraction==0.5&&((long long)whole%2)))
        return whole+(value<0?-1:1);
    return whole;
}
void __cxa_bad_typeid(void){abort();}

// Wyzar exposes no system zone database. ICU has its own zone data.
long __timezone;
char* tzname[2]={"UTC","UTC"};
void tzset(void){__timezone=0;tzname[0]=tzname[1]="UTC";}
// libstdc++ must use atomic reference counts in a multithreaded guest.
char __libc_single_threaded = 0;
extern long long __tm_to_secs(const struct tm*);
extern int __secs_to_tm(long long,struct tm*);
struct tm* localtime_r(const time_t* t,struct tm* out){
    if(__secs_to_tm(*t,out)){errno=EOVERFLOW;return NULL;}
    out->tm_zone="UTC";out->tm_gmtoff=0;out->tm_isdst=0;
    return out;
}
time_t timegm(struct tm* value){
    time_t seconds=__tm_to_secs(value);
    struct tm normalized;
    if(!localtime_r(&seconds,&normalized))return (time_t)-1;
    *value=normalized;
    return seconds;
}
time_t mktime(struct tm* value){return timegm(value);}
struct tm* localtime(const time_t* t){
    static _Thread_local struct tm result;
    return localtime_r(t,&result);
}

// Only the scalar formats used for JSC option parsing are supported.
int sscanf(const char* text,const char* fmt,...){
    va_list args;va_start(args,fmt);
    int read=0;
    while(*fmt){
        if(*fmt==' '){++fmt;continue;}
        if(*fmt!='%'){if(*fmt++!=*text++)break;continue;}
        ++fmt;
        char* end;
        if(*fmt=='d'){
            long value=strtol(text,&end,10);
            if(text==end)break;
            *va_arg(args,int*)=value;++fmt;
        }else if(*fmt=='u'||!strncmp(fmt,"zu",2)){
            unsigned long value=strtoul(text,&end,10);
            if(text==end)break;
            if(*fmt=='u'){*va_arg(args,unsigned*)=value;++fmt;}
            else {*va_arg(args,size_t*)=value;fmt+=2;}
        }else if(!strncmp(fmt,"lf",2)){
            double value=strtod(text,&end);
            if(text==end)break;
            *va_arg(args,double*)=value;fmt+=2;
        }else break;
        text=end;++read;
    }
    va_end(args);
    return read;
}
// The base runtime uses a null sentinel for stderr. Give stdout a
// distinct token and keep libc's opaque stream data out of the guest.
static _Alignas(FILE) unsigned char stdout_token;
FILE* stdout=(FILE*)&stdout_token;
int printf(const char* fmt,...){
    char buf[512];va_list args;
    va_start(args,fmt);int n=vsnprintf(buf,sizeof(buf),fmt,args);va_end(args);
    if(n<=0)return n;
    return native_platform_call(1,1,(uintptr_t)buf,n<sizeof(buf)?n:sizeof(buf)-1);
}
ssize_t write(int fd,const void* buf,size_t n){
    if(fd==1||fd==2)return native_platform_call(1,fd,(uintptr_t)buf,n);
    errno=EBADF;return -1;
}
static int unavailable(int error){errno=error;return -1;}
// Reserve virtual descriptors only for the OS random device requested by WTF.
static unsigned random_fds;
int open(const char* path,int flags,...){
    if(flags||strcmp(path,"/dev/urandom"))return unavailable(EACCES);
    for(unsigned i=0;i<16;++i)if(!(random_fds&(1u<<i))){
        random_fds|=1u<<i;
        return 3+i;
    }
    return unavailable(EMFILE);
}
// Page descriptors are owned by WebCore. Other JSC binaries never install them.
__attribute__((weak)) int wyzar_page_dup(int fd){return unavailable(EBADF);}
__attribute__((weak)) int wyzar_page_close(int fd){return unavailable(EBADF);}
int dup(int fd){
    if(fd>=64)return wyzar_page_dup(fd);
    // Each random descriptor is a stateless stream. Duplicates can be
    // closed independently and have the same access as the original.
    if(fd>=3&&fd<19&&(random_fds&(1u<<(fd-3))))
        return open("/dev/urandom",0);
    return unavailable(fd==1||fd==2?ENOTSUP:EBADF);
}
off_t lseek(int fd,off_t offset,int whence){
    // Only streams exist here. A seek cannot grant access to a host file.
    if(fd==1||fd==2||(fd>=3&&fd<19&&(random_fds&(1u<<(fd-3)))))
        return unavailable(ESPIPE);
    return unavailable(EBADF);
}
int mkostemp(char* pattern,int flags){return unavailable(EACCES);}
FILE* fopen(const char* path,const char* mode){errno=EACCES;return NULL;}
char* fgets(char* buf,int n,FILE* f){errno=EBADF;return NULL;}
size_t fread(void* buf,size_t n,size_t count,FILE* f){errno=EBADF;return 0;}
int fseek(FILE* f,long off,int whence){return unavailable(EBADF);}
long ftell(FILE* f){return unavailable(EBADF);}
int fclose(FILE* f){return unavailable(EBADF);}
int setvbuf(FILE* f,char* buf,int mode,size_t n){return unavailable(ENOTSUP);}
ssize_t read(int fd,void* buf,size_t n){
    if(fd<3||fd>=19||!(random_fds&(1u<<(fd-3))))return unavailable(EBADF);
    if(!n)return 0;
    size_t bytes=n<256?n:256;
    // Entropy may still be initializing when this is the first user task.
    for(unsigned attempt=0;attempt<32;++attempt){
        int result=native_secure_random(buf,bytes);
        if(result==(int)bytes)return result;
        if(result!=-EAGAIN)break;
        native_platform_call(35,1,0,0);
    }
    return unavailable(EIO);
}
int close(int fd){
    if(fd>=64)return wyzar_page_close(fd);
    if(fd<3||fd>=19||!(random_fds&(1u<<(fd-3))))return unavailable(EBADF);
    random_fds&=~(1u<<(fd-3));
    return 0;
}
// Path metadata is subject to the same restriction as fopen.
int stat(const char* path,struct stat* out){return unavailable(EACCES);}
int fstat(int fd,struct stat* out){return unavailable(EBADF);}
int fsync(int fd){return unavailable(EBADF);}
int ftruncate(int fd,off_t n){return unavailable(EBADF);}
int prctl(int op,...){return unavailable(ENOSYS);}
void* dlopen(const char* name,int flags){errno=ENOTSUP;return NULL;}
void* dlsym(void* lib,const char* name){errno=ENOTSUP;return NULL;}
int dlclose(void* lib){return unavailable(ENOTSUP);}
int dladdr(const void* p,Dl_info* info){return 0;}
int dl_iterate_phdr(int (*callback)(struct dl_phdr_info*,size_t,void*),void* arg){
    // No shared objects in the static guest.
    return 0;
}

static int pages(void* p,size_t n,int write){
    uintptr_t start=(uintptr_t)p;
    if(start%4096)return unavailable(EINVAL);
    if(start<VM_BASE||n>VM_BYTES||start-VM_BASE>VM_BYTES-n)return unavailable(ENOMEM);
    for(size_t i=0;i<n;i+=4096){
        long prot=native_platform_call(SYS_PRIVATE_VM,start+i,1,VM_QUERY);
        if(prot<0||(write&&!(prot&VM_WRITE)))return unavailable(ENOMEM);
    }
    return 0;
}
int mincore(void* p,size_t n,unsigned char* vec){
    if(pages(p,n,0))return -1;
    memset(vec,1,(n+4095)/4096);
    return 0;
}
int madvise(void* p,size_t n,int op){
    if(op==MADV_DONTNEED){
        if(pages(p,n,1))return -1;
        memset(p,0,n);
        return 0;
    }
    if(op==MADV_NORMAL||op==MADV_WILLNEED||op==MADV_FREE)return pages(p,n,0);
    return unavailable(EINVAL);
}

// Fixed options for the cooperative interpreter. No inherited environment.
char* __wrap_getenv(const char* name){
    // Script-heavy WebKit pages need more Structure blocks than the small
    // interpreter fixture. Keep the reservation within the 32 MiB VM budget.
    if(!strcmp(name,"JSC_structureHeapSizeInKB"))return "8192";
    if(!strcmp(name,"JSC_useConcurrentGC"))return "false";
    if(!strcmp(name,"JSC_usePollingTraps"))return "true";
    if(!strcmp(name,"JSC_numberOfGCMarkers"))return "1";
    return NULL;
}
size_t fwrite(const void* data,size_t size,size_t count,FILE* stream){
    if(!size||!count)return 0;
    if(count>SIZE_MAX/size){errno=EOVERFLOW;return 0;}
    if(stream!=stdout&&stream!=stderr){errno=EBADF;return 0;}
    ssize_t bytes=write(stream==stdout?1:2,data,size*count);
    return bytes<0?0:(size_t)bytes/size;
}
