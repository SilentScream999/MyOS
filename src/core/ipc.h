#pragma once
#include "ipc_abi.h"

// Exactly one endpoint belongs to the child, the other to its direct
// parent. A direction has its own FIFO, so backpressure is independent.
namespace ipc {
struct Queue {
    struct Frame {uint32_t length;uint8_t bytes[IPC_MAX];};
    Frame frames[2];
    unsigned first,count;
    int push(const uint8_t* data,unsigned size){
        if(count==2)return IPC_AGAIN;
        Frame& f=frames[(first+count)%2];
        for(unsigned i=0;i<size;++i)f.bytes[i]=data[i];
        f.length=size;
        ++count;
        return size;
    }
    int pop(uint8_t* data,unsigned size,bool closed){
        if(!count)return closed?0:IPC_AGAIN;
        Frame& f=frames[first];
        if(size<f.length)return IPC_SIZE;
        for(unsigned i=0;i<f.length;++i)data[i]=f.bytes[i];
        first^=1;
        --count;
        return f.length;
    }
};
struct Channel {
    Queue inbox[2];
    bool closed[2];
    int transfer(bool child,unsigned op,uint8_t* data,unsigned size,bool peer_gone){
        if(closed[child])return IPC_BAD_PEER;
        if(op==IPC_CLOSE){
            if(size||data)return IPC_INVALID;
            closed[child]=true;
            return 0;
        }
        if(op!=IPC_SEND&&op!=IPC_RECV)return IPC_INVALID;
        if(!size||size>IPC_MAX)return IPC_SIZE;
        if(!data)return IPC_BAD_ADDRESS;
        bool gone=peer_gone||closed[!child];
        if(op==IPC_RECV)return inbox[child].pop(data,size,gone);
        return gone?IPC_CLOSED:inbox[!child].push(data,size);
    }
};
}
