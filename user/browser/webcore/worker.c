#include "user/browser/ipc.h"
#include "user/browser/sdk/pthread.h"
#include <JavaScriptCore/JSContextRef.h>
extern void browser_runtime_init(void);
extern unsigned render_web_frame(void);
int web_transfer(unsigned send,void* buffer,unsigned bytes){
    unsigned char* data=buffer;
    unsigned wait=1;
    while(bytes){
        int n=bytes>IPC_MAX?IPC_MAX:bytes;
        int r=browser_ipc(0,send?IPC_SEND:IPC_RECV,data,n);
        if(r==IPC_AGAIN){
            native_platform_call(35,wait,0,0);
            if(!send&&wait<16)wait*=2;
            continue;
        }
        wait=1;
        if(r!=n)return 0;
        data+=n;bytes-=n;
    }
    return 1;
}
static void* render(void* unused){
    if(!JSGlobalContextCreate(0))return 0;
    // The worker owns WebCore's main thread until process exit.
    unsigned result=render_web_frame();
    native_platform_call(60,result,0,0);
    return 0;
}
void _start(void){
    browser_runtime_init();
    if(!browser_ipc(0,IPC_RESTRICT_PAGE,0,0)&&browser_ipc(0,IPC_SPAWN,0,0)==-1){
        pthread_attr_t attr;
        pthread_t thread;
        if(!pthread_attr_init(&attr)&&!pthread_attr_setstacksize(&attr,2*1024*1024)&&
           !pthread_create(&thread,&attr,render,0))pthread_join(thread,0);
    }
    native_platform_call(60,1,0,0);
    for(;;){}
}
