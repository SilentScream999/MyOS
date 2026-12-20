#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "RasterBytes.h"

// Foreground-thread cache. Only identical pixels, geometry and kernel
// parameters can share a result. Each worker owns its own bounded entries.
class WyzarBlurMemo {
public:
    struct Key {
        uint32_t width,height,x,y,alpha,edge;
        bool operator==(const Key&) const = default;
    };
    static constexpr size_t imageLimit=6*1024*1024;
    uint32_t hits{},misses{},skipped{};
private:
    struct Entry {
        Key key{};
        uint8_t* bytes{};
        size_t length{},capacity{};
        uint64_t age{};
    } entries[2];
    uint64_t serial{};
public:
    WyzarBlurMemo()=default;
    WyzarBlurMemo(const WyzarBlurMemo&)=delete;
    WyzarBlurMemo& operator=(const WyzarBlurMemo&)=delete;
    ~WyzarBlurMemo(){for(auto& entry:entries)free(entry.bytes);}
    template<class Compute>
    bool apply(uint8_t* pixels,size_t length,const Key& key,Compute compute){
        if(!pixels || !length || length>imageLimit ||
            uint64_t(key.width)*key.height*4!=length){
            ++skipped;return compute();
        }
        for(auto& entry:entries){
            if(entry.length==length && entry.key==key &&
                wyzarRasterEqual(entry.bytes,pixels,length)){
                memcpy(pixels,entry.bytes+length,length);
                entry.age=++serial;++hits;return true;
            }
        }
        ++misses;
        auto& victim=entries[entries[0].age<=entries[1].age?0:1];
        if(victim.capacity<length){
            free(victim.bytes);victim={};
            size_t capacity=1024*1024;
            while(capacity<length)capacity*=2;
            if(capacity>imageLimit)capacity=imageLimit;
            victim.bytes=static_cast<uint8_t*>(malloc(capacity*2));
            if(!victim.bytes){++skipped;return compute();}
            victim.capacity=capacity;
        }
        victim.length=0; // A failed computation never creates a cache entry.
        memcpy(victim.bytes,pixels,length);
        if(!compute())return false;
        memcpy(victim.bytes+length,pixels,length);
        victim.key=key;victim.length=length;victim.age=++serial;
        return true;
    }
};
