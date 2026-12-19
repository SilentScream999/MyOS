#include "user/browser/ipc.h"
#include "src/core/vm_abi.h"
#include <string.h>

// Publish consumes the private allocation. Only the parent can map it.
int web_publish(const uint32_t* pixels,unsigned width,unsigned height){
    if(!width||!height||width>IPC_MAX_PIXELS/height)return 0;
    unsigned bytes=width*height*4;
    int64_t address=native_platform_call(SYS_PRIVATE_VM,0,bytes,VM_READ|VM_WRITE);
    if(address<=0)return 0;
    memcpy((void*)address,pixels,bytes);
    if(!browser_publish((uint32_t*)address,width,height))return 1;
    native_platform_call(SYS_PRIVATE_VM,address,bytes,VM_RELEASE);
    return 0;
}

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
