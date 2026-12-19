#include <cassert>
#include <cstdio>
#include <cstring>
#include "src/core/ipc.h"

int main(){
    ipc::Channel page{};
    assert(!page.expired(0,true));
    page.pageWorker=page.restrictedChild=true;
    assert(page.canAllocate(4096,IPC_PAGE_HEAP_BYTES-4096));
    assert(!page.canAllocate(4096,IPC_PAGE_HEAP_BYTES-4095));
    assert(!page.canAllocate(IPC_PAGE_HEAP_BYTES+1,1));
    page.webCoreWorker=true;
    static_assert(IPC_WEBCORE_HEAP_BYTES==256ull*1024*1024);
    assert(page.canAllocate(IPC_WEBCORE_HEAP_BYTES-4096,4096));
    assert(!page.canAllocate(IPC_WEBCORE_HEAP_BYTES-4096,4097));
    assert(!page.canAllocate(IPC_WEBCORE_HEAP_BYTES+1,1));
    page.progress(IPC_RECV,64,100);
    assert(!page.expired(100+IPC_PAGE_TURN_MS,false));
    assert(page.expired(100+IPC_WEBCORE_TURN_MS,false));
    page.progress(IPC_SEND,64,200);
    page.webCoreWorker=false;
    assert(!page.expired(10000,false)&&page.expired(0,true));
    page.progress(IPC_RECV,64,100);
    page.progress(IPC_RECV,IPC_AGAIN,200);
    page.progress(IPC_SEND,IPC_AGAIN,300);
    assert(!page.expired(99+IPC_PAGE_TURN_MS,false)&&page.expired(100+IPC_PAGE_TURN_MS,false));
    page.progress(IPC_SEND,64,400);
    assert(!page.expired(10000,false));
    page.closed[0]=true;
    assert(page.expired(500,false));
    ipc::Channel pipe{};
    unsigned char data[IPC_MAX]={}, out[IPC_MAX]={};
    auto send=[&](bool child,unsigned n=sizeof(data)){
        return pipe.transfer(child,IPC_SEND,data,n,false);
    };
    auto read=[&](bool child,unsigned n=sizeof(out)){
        return pipe.transfer(child,IPC_RECV,out,n,false);
    };
    assert(read(true)==IPC_AGAIN&&read(false)==IPC_AGAIN);
    assert(send(false,0)==IPC_SIZE&&send(false,IPC_MAX+1)==IPC_SIZE);
    assert(pipe.transfer(true,IPC_SEND,nullptr,1,false)==IPC_BAD_ADDRESS);
    assert(pipe.transfer(true,99,data,1,false)==IPC_INVALID);
    for(unsigned i=0;i<128;++i){
        memset(data,i,sizeof(data));
        assert(send(false)==IPC_MAX);
        data[0]=i+1;
        assert(send(false,1)==1&&send(false,1)==IPC_AGAIN);
        assert(send(true,1)==1&&read(false)==1&&out[0]==i+1);
        assert(read(true,IPC_MAX-1)==IPC_SIZE&&out[0]==i+1);
        assert(read(true)==IPC_MAX);
        for(auto byte:out)assert(byte==i);
        assert(read(true)==1&&out[0]==i+1&&read(true)==IPC_AGAIN);
    }
    assert(send(true,1)==1);
    assert(pipe.transfer(true,IPC_CLOSE,nullptr,0,false)==0);
    assert(send(true)==IPC_BAD_PEER&&send(false)==IPC_CLOSED);
    assert(read(false)==1&&read(false)==0);
    ipc::Channel orphan{};
    assert(orphan.transfer(false,IPC_SEND,data,1,false)==1);
    assert(orphan.transfer(true,IPC_RECV,out,1,true)==1);
    assert(orphan.transfer(true,IPC_RECV,out,1,true)==0);
    assert(orphan.transfer(true,IPC_SEND,data,1,true)==IPC_CLOSED);
    puts("PASS: bounded IPC, full duplex, backpressure, truncation, close and orphan draining");
}
