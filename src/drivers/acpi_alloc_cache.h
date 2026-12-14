#pragma once
#include <stdint.h>
#include <stddef.h>

// Bounded small-allocation cache for runtime AML. Caller serializes metadata.
// Namespace setup and exhausted/large allocations use the ordinary heap.
struct AcpiAllocCache {
    static constexpr size_t bin_bytes=16384,bins=5;
    alignas(16) uint8_t data[bin_bytes*bins]{};
    uint64_t used[bins][4]{};
    enum class Release { Foreign, Freed, Invalid };
    void* allocate(size_t bytes){
        if(!bytes||bytes>1024)return nullptr;
        unsigned bin=0;
        while(bytes>(64u<<bin))++bin;
        unsigned slots=256u>>bin;
        for(unsigned word=0;word<(slots+63)/64;++word){
            uint64_t valid=slots<64?((uint64_t(1)<<slots)-1):UINT64_MAX;
            uint64_t available=~used[bin][word]&valid;
            if(!available)continue;
            unsigned bit=__builtin_ctzll(available);
            used[bin][word]|=uint64_t(1)<<bit;
            return data+bin*bin_bytes+(word*64+bit)*(64u<<bin);
        }
        return nullptr;
    }
    Release release(void* pointer){
        uintptr_t address=(uintptr_t)pointer,base=(uintptr_t)data;
        if(address<base||address-base>=sizeof(data))return Release::Foreign;
        size_t offset=address-base;
        unsigned bin=offset/bin_bytes,size=64u<<bin;
        unsigned within=offset%bin_bytes;
        if(within%size)return Release::Invalid;
        unsigned slot=within/size;
        uint64_t mask=uint64_t(1)<<(slot%64);
        auto& word=used[bin][slot/64];
        if(!(word&mask))return Release::Invalid;
        word&=~mask;
        return Release::Freed;
    }
};
