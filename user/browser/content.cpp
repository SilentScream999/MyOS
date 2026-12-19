#include "content_process.h"
#include "engine.h"
#include "ipc.h"
#ifdef BROWSER_JSC
#include "sdk/pthread.h"
#endif
static bool transfer(unsigned op,void* data,unsigned length,unsigned pause){
    auto* p=(char*)data;
    while(length){
        int size=length>IPC_MAX?IPC_MAX:length;
        int r=browser_ipc(0,op,p,size);
        if(r==IPC_AGAIN){native_platform_call(35,pause,0,0);continue;}
        if(r!=size)return false;
        p+=size;length-=size;
    }
    return true;
}
#ifdef BROWSER_JSC
static void* pageWorker(void*){
    int result=reader::servePage(transfer);
    stop_scripts();
    return (void*)(uintptr_t)result;
}
#endif
static int process(){
    // Fail closed on kernels without one-way IPC confinement.
#ifdef BROWSER_JSC
    if(browser_ipc(0,IPC_RESTRICT_PAGE,nullptr,0)!=0)return 1;
    if(browser_ipc(0,IPC_RESTRICT_PAGE,nullptr,0)!=-1||
       browser_ipc(0,IPC_PUBLISH,nullptr,0)!=-1||
       native_platform_call(SYS_SECURE_RANDOM,0,0,PLATFORM_RANDOM_INFO)!=-1||
       native_platform_call(238,IPC_PAGE_HEAP_BYTES+1,0,0)!=-1)return 2;
#else
    if(browser_ipc(0,IPC_RESTRICT_SELF,nullptr,0)!=0)return 1;
#endif
    if(browser_ipc(0,IPC_RESTRICT_SELF,nullptr,0)!=-1||
       browser_ipc(0,IPC_SPAWN,nullptr,0)!=-1||
       native_platform_call(SYS_PLATFORM_CLOCK,PLATFORM_CLOCK_GET,0,0)!=-1)return 2;
#ifdef BROWSER_JSC
    // The ELF entry stack is only 128 KiB. All VM entry and cleanup
    // belongs to this guarded worker, including subsequent event turns.
    pthread_attr_t attr;
    pthread_t thread;
    void* result=nullptr;
    if(pthread_attr_init(&attr)||pthread_attr_setstacksize(&attr,2*1024*1024)||
       pthread_create(&thread,&attr,pageWorker,nullptr)||pthread_attr_destroy(&attr)||
       pthread_join(thread,&result))return 7;
    return (int)(uintptr_t)result;
#else
    int result=reader::servePage(transfer);
    stop_scripts();
    return result;
#endif
}
extern "C" void _start(){
    browser_runtime_init();
    int rc=process();
    browser_runtime_shutdown();
    native_platform_call(60,rc,0,0);
    for(;;){}
}
