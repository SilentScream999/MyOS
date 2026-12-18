#include "user/browser/ipc.h"
#include "src/core/vm_abi.h"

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
        // A 128x97 surface spans 13 pages, well beyond the packet limit.
        if(pixels[0]==0xff000000u){
            int64_t addr=native_platform_call(SYS_PRIVATE_VM,0,128*97*4,VM_READ|VM_WRITE);
            if(addr<0)return 8;
            uint32_t* image=(uint32_t*)addr;
            for(unsigned y=0;y<97;++y)for(unsigned x=0;x<128;++x)
                image[y*128+x]=0xff000000u|(y<<8)|x;
            image[128*97]=0xdeadbeef;
            if(browser_publish(image,4096,4096)!=IPC_INVALID)return 9;
            if(browser_publish(image,128,97))return 10;
            if(native_platform_call(SYS_PRIVATE_VM,addr,1,VM_QUERY)>=0)return 11;
            if(browser_publish(image,128,97)!=IPC_AGAIN)return 12;
        }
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
