#include "content_process.h"
#include "engine.h"
#include "ipc.h"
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
static int process(){
    // Fail closed on kernels without one-way IPC confinement.
    if(browser_ipc(0,IPC_RESTRICT_SELF,nullptr,0)!=0)return 1;
    if(browser_ipc(0,IPC_RESTRICT_SELF,nullptr,0)!=-1||
       browser_ipc(0,IPC_SPAWN,nullptr,0)!=-1||
       native_platform_call(SYS_PLATFORM_CLOCK,PLATFORM_CLOCK_GET,0,0)!=-1)return 2;
    return reader::servePage(transfer);
}
extern "C" void _start(){
    browser_runtime_init();
    int rc=process();
    stop_scripts();
    browser_runtime_shutdown();
    native_platform_call(60,rc,0,0);
    for(;;){}
}
