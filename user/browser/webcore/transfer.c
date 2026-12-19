#include "user/browser/ipc.h"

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
