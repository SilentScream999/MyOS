#include "user/browser/ipc.h"
#include "src/core/vm_abi.h"
#include <string.h>

#include "user/browser/sdk/pthread.h"
#include <JavaScriptCore/JSContextRef.h>
extern void browser_runtime_init(void);
extern unsigned render_web_frame(void);
extern unsigned wyzar_start_process(volatile uint64_t*);
int web_resource(void* buffer,unsigned bytes,unsigned tag){
    IpcResource resource={0,bytes,tag};
    if(browser_ipc(0,IPC_TAKE_RESOURCE,&resource,sizeof(resource)))return 0;
    memcpy(buffer,(const void*)resource.address,bytes);
    return !native_platform_call(SYS_PRIVATE_VM,resource.address,bytes,VM_RELEASE);
}
static void* render(void* unused){
    if(wyzar_start_process(0) || !JSGlobalContextCreate(0))return 0;
    // The worker owns WebCore's main thread until process exit.
    unsigned result=render_web_frame();
    native_platform_call(60,result,0,0);
    return 0;
}
void _start(void){
    browser_runtime_init();
    if(!browser_ipc(0,IPC_RESTRICT_WEBCORE,0,0)&&browser_ipc(0,IPC_SPAWN,0,0)==-1){
        pthread_attr_t attr;
        pthread_t thread;
        if(!pthread_attr_init(&attr)&&!pthread_attr_setstacksize(&attr,2*1024*1024)&&
           !pthread_create(&thread,&attr,render,0))pthread_join(thread,0);
    }
    native_platform_call(60,1,0,0);
    for(;;){}
}
