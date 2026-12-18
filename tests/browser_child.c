#include "user/browser/ipc.h"

// A separate ELF and address space. Exchange a frame and return a
// second packet just before exit to exercise draining and EOF.
static int serve(void){
    uint32_t pixels[IPC_MAX/4];
    if(browser_ipc(1,IPC_RECV,pixels,4)!=IPC_BAD_PEER)return 1;
    uint64_t deadline=native_monotonic_ms()+3000;
    while(native_monotonic_ms()<deadline){
        int r=browser_ipc(0,IPC_RECV,pixels,sizeof(pixels));
        if(r==IPC_AGAIN){native_platform_call(35,2,0,0);continue;}
        if(r!=sizeof(pixels))return 2;
        int close_early=pixels[0]==0xff004000u;
        for(unsigned i=0;i<IPC_MAX/4;++i)pixels[i]^=0x00ffffff;
        if(browser_ipc(0,IPC_SEND,pixels,sizeof(pixels))!=sizeof(pixels))return 3;
        uint32_t marker=0x77aa;
        if(browser_ipc(0,IPC_SEND,&marker,sizeof(marker))!=sizeof(marker))return 4;
        if(close_early){
            if(browser_ipc(0,IPC_CLOSE,0,0))return 6;
            if(browser_ipc(0,IPC_SEND,&marker,sizeof(marker))!=IPC_BAD_PEER)return 7;
        }
        return 0;
    }
    return 5;
}
void _start(void){
    native_platform_call(60,serve(),0,0);
    for(;;){}
}
