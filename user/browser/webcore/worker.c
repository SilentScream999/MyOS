#include "user/browser/ipc.h"
#include "src/core/vm_abi.h"
#include <string.h>

#include "user/browser/sdk/pthread.h"

// The restricted worker has only a monotonic clock. Sample UTC before
// restriction, then advance it without granting any more system calls.
// This wrapper is linked into the page worker only, never the TLS broker.
static uint64_t utcStart, tickStart;
extern int __real_clock_gettime(clockid_t,struct timespec*);
int __wrap_clock_gettime(clockid_t clock,struct timespec* out){
    if(clock!=CLOCK_REALTIME)return __real_clock_gettime(clock,out);
    uint64_t now=native_monotonic_ms();
    if(now==UINT64_MAX||now<tickStart){*out=(struct timespec){0,0};return -1;}
    uint64_t elapsed=now-tickStart;
    out->tv_sec=utcStart+elapsed/1000;
    out->tv_nsec=(elapsed%1000)*1000000;
    return 0;
}
extern void browser_runtime_init(void);
extern unsigned render_web_frame(void);
extern size_t wyzarHeapBytes(void);
// Record the failing allocation site instead of the generic abort in JSC.
// The Wyzar C-loop port uses the Itanium C++ ABI for this static link.
__attribute__((noreturn)) void __wrap__ZN3JSC24handleResourceExhaustionEPKciS1_S1_NS_22ResourceExhaustionCodeES1_S1_(
    const char* file,int line,const char* function,const char* expression,int code,const char* name,const char* reason){
    uintptr_t site=(uintptr_t)__builtin_return_address(0)-1;
    native_platform_call(60,((uint64_t)code<<56)|((wyzarHeapBytes()>>20)<<40)|site,0,0);
    for(;;){}
}
extern unsigned wyzar_start_process(volatile uint64_t*);
// Preserve the caller for the diagnostic kernel even when libc cannot log.
__attribute__((noreturn)) void __wrap_abort(void){
    native_platform_call(60,(uintptr_t)__builtin_return_address(0)-1,0,0);
    for(;;){}
}
int web_resource(void* buffer,unsigned bytes,unsigned tag){
    IpcResource resource={0,bytes,tag};
    if(browser_ipc(0,IPC_TAKE_RESOURCE,&resource,sizeof(resource)))return 0;
    memcpy(buffer,(const void*)resource.address,bytes);
    return !native_platform_call(SYS_PRIVATE_VM,resource.address,bytes,VM_RELEASE);
}
static void* render(void* unused){
    if(wyzar_start_process(0))return 0;
    // The worker owns WebCore's main thread until process exit.
    unsigned result=render_web_frame();
    native_platform_call(60,result,0,0);
    return 0;
}
void _start(void){
    PlatformClockInfo sample;
    if(!native_clock_info(&sample)&&(sample.flags&PLATFORM_CLOCK_UTC_VALID)){
        utcStart=sample.utc_seconds;
        tickStart=sample.monotonic_ms;
    }else tickStart=native_monotonic_ms();
    browser_runtime_init();
    if(!browser_ipc(0,IPC_RESTRICT_WEBCORE,0,0)&&browser_ipc(0,IPC_SPAWN,0,0)==-1){
        pthread_attr_t attr;
        pthread_t thread;
        if(!pthread_attr_init(&attr)&&!pthread_attr_setstacksize(&attr,4*1024*1024)&&
           !pthread_create(&thread,&attr,render,0))pthread_join(thread,0);
    }
    native_platform_call(60,1,0,0);
    for(;;){}
}
