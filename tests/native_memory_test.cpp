#include <cassert>
#include <cstring>
#include <cstdio>
#define NATIVE_HOST_TEST
#include "user/native_memory.h"
static uint64_t native_call(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t){return -1;}
int main(){
    NativeHeap<1024*1024> heap;
    assert(!heap.committed&&!native_memory::requests);
    assert(!heap.allocate(0)&&!heap.allocate(UINT64_MAX));
    auto* first=(uint8_t*)heap.allocate(1000);assert(first&&heap.committed==65536);
    memset(first,0x57,1000);
    auto* second=(uint8_t*)heap.allocate(200000);assert(second);
    for(unsigned i=0;i<1000;++i)assert(first[i]==0x57);
    auto before=native_memory::requests;
    heap.release(second);heap.release(first);
    first=(uint8_t*)heap.allocate(1000);assert(first&&native_memory::requests==before);
    heap.release(first);
    auto* full=heap.allocate(1024*1024-sizeof(decltype(heap)::Block));assert(full);
    assert(!heap.allocate(16));heap.release(full);
    NativeHeap<2*1024*1024> preparation;
    unsigned steps=0;
    while(true){
        auto bytes=native_memory::requested_bytes;
        int rc=preparation.prepare(800000,65536);
        assert(native_memory::requested_bytes-bytes<=65536);++steps;
        if(!rc)break;assert(rc==1&&steps<32);
    }
    assert(steps>1);
    auto* held=preparation.allocate(800000);assert(held);memset(held,0x71,800000);
    auto committed=preparation.committed;native_memory::fail_requests=true;
    assert(!preparation.allocate(1000000)&&preparation.committed==committed);
    for(unsigned i=0;i<800000;++i)assert(((uint8_t*)held)[i]==0x71);
    native_memory::fail_requests=false;preparation.release(held);
    // Independent arenas may interleave. Never merge across another owner's
    // pages, even when both neighboring blocks in this heap are free.
    NativeHeap<2*1024*1024> separated;
    auto* a=separated.allocate(1000);assert(a);
    auto* gap=(uint8_t*)native_memory::reserve(4096);assert(gap);memset(gap,0xa5,4096);
    auto* b=separated.allocate(100000);assert(b);
    separated.release(a);separated.release(b);assert(separated.allocate(200000));
    for(unsigned i=0;i<4096;++i)assert(gap[i]==0xa5);
    NativeBuffer<uint32_t,4096> buffer;
    assert(!buffer.data&&!buffer.capacity&&buffer.ensure(128));buffer[5]=99;
    assert(buffer.ensure(1024)&&buffer[5]==99&&!buffer.ensure(4097));
    puts("PASS: native lazy launch, bounded growth/preparation, coalescing, gaps, reuse, limits and failure preservation");
}
