#include <cassert>
#include <cstring>
#include <vector>
#include "src/drivers/acpi_alloc_cache.h"
static AcpiAllocCache cache;
int main(){
    assert(!cache.allocate(0)&&!cache.allocate(1025));
    int outside=0;assert(cache.release(&outside)==AcpiAllocCache::Release::Foreign);
    for(unsigned bin=0;bin<5;++bin){
        unsigned size=64u<<bin,count=256u>>bin;
        std::vector<void*> allocations;
        for(unsigned i=0;i<count;++i){
            void* p=cache.allocate(size);
            assert(p&&!(uintptr_t(p)%16));
            memset(p,i,size);allocations.push_back(p);
        }
        assert(!cache.allocate(size)); // Caller can fall back to the heap.
        for(unsigned i=0;i<count;++i){
            auto* p=(uint8_t*)allocations[i];
            for(unsigned j=0;j<size;++j)assert(p[j]==uint8_t(i));
        }
        assert(cache.release((uint8_t*)allocations[0]+1)==AcpiAllocCache::Release::Invalid);
        for(void* p:allocations)assert(cache.release(p)==AcpiAllocCache::Release::Freed);
        assert(cache.release(allocations[0])==AcpiAllocCache::Release::Invalid);
        void* again=cache.allocate(size);assert(again==allocations[0]);
        assert(cache.release(again)==AcpiAllocCache::Release::Freed);
    }
    struct Live {void* pointer;unsigned bytes;uint8_t pattern;};
    std::vector<Live> live;
    uint32_t random=42;
    for(unsigned i=0;i<20000;++i){
        random=random*1664525+1013904223;
        if(!live.empty()&&(random&3)==0){
            unsigned index=(random>>8)%live.size();auto item=live[index];
            for(unsigned j=0;j<item.bytes;++j)assert(((uint8_t*)item.pointer)[j]==item.pattern);
            assert(cache.release(item.pointer)==AcpiAllocCache::Release::Freed);
            live.erase(live.begin()+index);
        }else{
            unsigned bytes=1+(random>>8)%1024;
            if(void* p=cache.allocate(bytes)){
                memset(p,uint8_t(random),bytes);live.push_back({p,bytes,uint8_t(random)});
            }
        }
    }
    for(auto item:live){
        for(unsigned j=0;j<item.bytes;++j)assert(((uint8_t*)item.pointer)[j]==item.pattern);
        assert(cache.release(item.pointer)==AcpiAllocCache::Release::Freed);
    }
}
