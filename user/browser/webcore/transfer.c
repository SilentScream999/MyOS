#include "user/browser/ipc.h"
#include "src/core/vm_abi.h"
#include <string.h>

// Cairo can paint straight into a transferable allocation. On success
// the worker loses its mapping and the parent acquires it read-only.
uint32_t* web_allocate_frame(unsigned width,unsigned height){
    if(!width||!height||width>IPC_WEBCORE_MAX_PIXELS/height)return NULL;
    int64_t addr=native_platform_call(SYS_PRIVATE_VM,0,width*height*4,VM_READ|VM_WRITE);
    return addr>0?(uint32_t*)addr:NULL;
}
void web_release_frame(uint32_t* pixels,unsigned bytes){
    native_platform_call(SYS_PRIVATE_VM,(uintptr_t)pixels,bytes,VM_RELEASE);
}
int web_publish(const uint32_t* pixels,unsigned width,unsigned height){
    return !browser_publish((uint32_t*)pixels,width,height);
}

// Move the hit-test table and frame metadata as a single read-only offer.
int web_offer_reply(const void* data,unsigned bytes){
    if(!bytes||bytes>IPC_RESOURCE_LIMIT)return 0;
    uint64_t addr=native_platform_call(SYS_PRIVATE_VM,0,bytes,VM_READ|VM_WRITE);
    if((int64_t)addr<=0)return 0;
    memcpy((void*)addr,data,bytes);
    IpcResource reply={addr,bytes,1};
    if(!browser_ipc(0,IPC_OFFER_REPLY,&reply,sizeof(reply)))return 1;
    native_platform_call(SYS_PRIVATE_VM,addr,bytes,VM_RELEASE);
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
