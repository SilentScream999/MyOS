#pragma once
#include <stdint.h>

// Diagnostic only. Nothing in this table authorizes credential release.
namespace tpm_handoff {
struct Guid {uint32_t a;uint16_t b,c;uint8_t d[8];};
constexpr Guid id{0x8c67de47,0x52ea,0x4714,{0x98,0x31,0x63,0xe6,0x29,0x14,0xf0,0x13}};
enum Result : uint32_t { unavailable, failed, sha1, sha256 };
struct Record {
    uint32_t magic=0x4d505457,version=1,size=sizeof(Record);
    Result result=unavailable;
};
struct Entry { Guid guid; uint64_t address; };
struct Table { uint64_t signature,unused[12],count,entries; };
static_assert(sizeof(Table)==120&&sizeof(Entry)==24&&sizeof(Record)==16);

template<class Map> inline const char* lookup(uint64_t address,Map map){
    auto* table=(const Table*)map(address,sizeof(Table));
    if(!table||table->signature!=0x5453595320494249ULL||!table->count||table->count>512)return nullptr;
    auto* entries=(const Entry*)map(table->entries,table->count*sizeof(Entry));
    if(!entries)return nullptr;
    for(unsigned i=0;i<table->count;++i){
        auto& g=entries[i].guid;
        if(g.a!=id.a||g.b!=id.b||g.c!=id.c)continue;
        bool match=true;
        for(unsigned j=0;j<8;++j)if(g.d[j]!=id.d[j])match=false;
        if(!match)continue;
        auto* r=(const Record*)map(entries[i].address,sizeof(Record));
        if(!r||r->magic!=Record{}.magic||r->version!=1||r->size!=sizeof(Record))return nullptr;
        switch(r->result){
        case sha1:return "UEFI: SHA-1 compatibility PCRs 0/4/7 readable";
        case sha256:return "UEFI: SHA-256 PCRs 0/4/7 readable";
        case failed:return "UEFI: PCR check failed";
        case unavailable:return "UEFI: TPM unavailable";
        default:return nullptr;
        }
    }
    return nullptr;
}
}
