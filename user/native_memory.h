#ifndef WYZAR_NATIVE_MEMORY_H
#define WYZAR_NATIVE_MEMORY_H
#ifdef NATIVE_HOST_TEST
#include <cstring>
#endif
#include "native_ui.h"

namespace native_memory {
#ifdef NATIVE_HOST_TEST
extern "C" void* aligned_alloc(unsigned long,unsigned long) noexcept;
static bool fail_requests;
static uint64_t requests,requested_bytes,largest_request;
static uint8_t* host_base;
static uint64_t host_used;
#endif
static void* reserve(uint64_t bytes){
#ifdef NATIVE_HOST_TEST
    if(fail_requests)return nullptr;
    ++requests;requested_bytes+=bytes;if(bytes>largest_request)largest_request=bytes;
#ifdef NATIVE_HOST_ARENA_BYTES
    constexpr uint64_t host_limit=NATIVE_HOST_ARENA_BYTES;
#else
    constexpr uint64_t host_limit=192ull*1024*1024;
#endif
    if(bytes>host_limit-host_used)return nullptr;
    if(!host_base)host_base=(uint8_t*)aligned_alloc(4096,host_limit);
    if(!host_base)return nullptr;
    auto* p=host_base+host_used;host_used+=bytes;memset(p,0,bytes);
    return p;
#else
    auto address=(int64_t)native_call(238,bytes);
    return address>0?(void*)address:nullptr;
#endif
}
}

// Explicit private allocation; blocks stay reusable until process exit. No
// allocation in the kernel compositor, GPU ownership changes or runtime trim.
template<uint64_t Limit> struct NativeHeap {
    struct alignas(16) Block {uint64_t size;Block* next;bool free;};
    Block* head=nullptr;
    uint64_t committed=0;
    static uint64_t align(uint64_t n){return (n+15)&~15ull;}
    Block* fit(uint64_t size){for(auto* b=head;b;b=b->next)if(b->free&&b->size>=size)return b;return nullptr;}
    // 0 ready, 1 more preparation needed, -1 failed. Screenshot bounds each
    // preparation step; synchronous clients still use kernel 64 KiB handoffs.
    int prepare(uint64_t size,uint64_t step=65536){
        if(!size||size>Limit-sizeof(Block))return -1;size=align(size);
        if(fit(size))return 0;
        auto* tail=head;while(tail&&tail->next)tail=tail->next;
        uint64_t needed=size+sizeof(Block);
        if(tail&&tail->free)needed-=tail->size+sizeof(Block);
        uint64_t bytes=(needed+65535)&~65535ull;
        if(bytes>step)bytes=step;
        if(!bytes||bytes%4096||bytes>Limit-committed)return -1;
        auto* block=(Block*)native_memory::reserve(bytes);if(!block)return -1;
        block->size=bytes-sizeof(Block);block->next=nullptr;block->free=true;
        if(tail){
            if(tail->free&&(uint8_t*)(tail+1)+tail->size==(uint8_t*)block)tail->size+=bytes;
            else tail->next=block;
        }else head=block;
        committed+=bytes;
        return fit(size)?0:1;
    }
    void* allocate(uint64_t size){
        if(!size||size>Limit-sizeof(Block))return nullptr;size=align(size);
        while(!fit(size))if(prepare(size,64ull*1024*1024)<0)return nullptr;
        auto* b=fit(size);
        if(b->size>=size+sizeof(Block)+16){
            auto* next=(Block*)((uint8_t*)(b+1)+size);
            next->size=b->size-size-sizeof(Block);next->next=b->next;next->free=true;
            b->next=next;b->size=size;
        }
        b->free=false;return b+1;
    }
    void release(void* pointer){
        if(!pointer)return;((Block*)pointer-1)->free=true;
        for(auto* b=head;b&&b->next;){
            if(b->free&&b->next->free&&(uint8_t*)(b+1)+b->size==(uint8_t*)b->next){
                b->size+=sizeof(Block)+b->next->size;b->next=b->next->next;
            }else b=b->next;
        }
    }
};
static NativeHeap<64ull*1024*1024> native_app_heap;
template<class T,uint64_t Max> struct NativeBuffer {
    T* data=nullptr;uint64_t capacity=0;
    void reset(){native_app_heap.release(data);data=nullptr;capacity=0;}
    bool ensure(uint64_t count,bool keep=true){
        if(count>Max)return false;if(count<=capacity)return true;
        auto* next=(T*)native_app_heap.allocate(count*sizeof(T));if(!next)return false;
        if(data){if(keep)memcpy(next,data,capacity*sizeof(T));native_app_heap.release(data);}
        data=next;capacity=count;return true;
    }
    T& operator[](uint64_t i){return data[i];}
    const T& operator[](uint64_t i)const{return data[i];}
    operator T*(){return data;}
    operator const T*()const{return data;}
};
#endif
