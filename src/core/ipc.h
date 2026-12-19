#pragma once
#include "ipc_abi.h"
#include "private_vm.h"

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
    bool restrictedChild;
    bool pageWorker;
    bool webCoreWorker;
    uint64_t deadline;
    bool expired(uint64_t now,bool orphan) const {
        return pageWorker&&(orphan||closed[0]||(deadline&&now>=deadline));
    }
    bool canAllocate(uint64_t committed,uint64_t bytes) const {
        const auto limit=webCoreWorker?IPC_WEBCORE_HEAP_BYTES:IPC_PAGE_HEAP_BYTES;
        return !pageWorker||(committed<=limit&&bytes<=limit-committed);
    }
    // A page turn runs from the last input chunk to the first reply.
    // Polls and failed writes never extend the budget. Idle tabs have no timer.
    void progress(unsigned op,int bytes,uint64_t now){
        if(pageWorker&&bytes>0){
            if(op==IPC_RECV)deadline=now+(webCoreWorker?IPC_WEBCORE_TURN_MS:IPC_PAGE_TURN_MS);
            if(op==IPC_SEND)deadline=0;
        }
    }
    // Only an opt-in child can submit. A pending frame belongs to the
    // channel until acquired or the child is reaped.
    uint64_t frames[IPC_MAX_PIXELS/1024];
    uint32_t width,height;
    // The channel owns either a frame or a resource, never both.
    uint32_t resourceBytes,resourceTag;
    template<class IO>
    int resource(IO& io,bool child,IpcResource* descriptor,bool gone){
        if(!webCoreWorker||closed[child])return IPC_BAD_PEER;
        IpcResource r=*descriptor;
        if(!r.tag||!r.bytes||r.bytes>IPC_RESOURCE_LIMIT)return IPC_INVALID;
        if(!child){
            if(gone||closed[1])return IPC_CLOSED;
            if(resourceBytes||width)return IPC_AGAIN;
            if(!r.address)return IPC_INVALID;
            int result=private_vm::control(io,r.address,r.bytes,VM_RELEASE,frames);
            if(result<0)return result;
            resourceBytes=r.bytes;
            resourceTag=r.tag;
        }else{
            if(!resourceBytes)return gone||closed[0]?IPC_CLOSED:IPC_AGAIN;
            if(r.tag!=resourceTag||r.bytes!=resourceBytes)return IPC_INVALID;
            auto address=private_vm::control(io,0,resourceBytes,VM_READ,frames);
            if(address<0)return address;
            descriptor->address=address;
            resourceBytes=resourceTag=0;
        }
        return 0;
    }
    template<class IO>
    int surface(IO& io,bool child,IpcSurface* descriptor,bool gone){
        if(closed[child])return IPC_BAD_PEER;
        if(child){
            if(gone||closed[0])return IPC_CLOSED;
            if(width||resourceBytes)return IPC_AGAIN;
            IpcSurface s=*descriptor;
            if(!s.address||!s.width||!s.height||s.width>4096||s.height>4096||
               s.width*s.height>IPC_MAX_PIXELS)return IPC_INVALID;
            int result=private_vm::control(io,s.address,s.width*s.height*4,VM_RELEASE,frames);
            if(result<0)return result;
            width=s.width;
            height=s.height;
        }else{
            if(!width)return gone||closed[1]?IPC_CLOSED:IPC_AGAIN;
            auto address=private_vm::control(io,0,width*height*4,VM_READ,frames);
            if(address<0)return address;
            *descriptor={(uint64_t)address,width,height};
            width=height=0;
        }
        return 0;
    }
    template<class Drop>
    void discard(Drop drop){
        unsigned bytes=resourceBytes?resourceBytes:width*height*4;
        for(unsigned i=0;i<(bytes+4095)/4096;++i)drop(frames[i]);
        resourceBytes=resourceTag=0;
        width=height=0;
    }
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
