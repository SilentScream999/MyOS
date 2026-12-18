#pragma once
#include "network_abi.h"
#include "../net/wifi_channel_history.h"
namespace wifi_profiles {
static_assert(sizeof(WifiSavedRow)==34&&sizeof(WifiPrivateProfile)==66);
inline void clear(void* p,unsigned n){while(n)((volatile uint8_t*)p)[--n]=0;}
inline bool same(const WifiSavedRow& a,const WifiSavedRow& b){
    if(!a.length||a.length>32||a.length!=b.length)return false;
    for(unsigned i=0;i<a.length;++i)if(a.ssid[i]!=b.ssid[i])return false;
    return true;
}
struct Profiles {
    unsigned count;
    WifiPrivateProfile entries[WIFI_PROFILE_LIMIT];
    bool valid()const{
        if(count>WIFI_PROFILE_LIMIT)return false;
        for(unsigned i=0;i<count;++i){
            auto& r=entries[i].row;
            if(!r.length||r.length>32||r.history>=30||r.band>WIFI_BAND_5)return false;
            for(unsigned j=0;j<i;++j)if(same(entries[j].row,r))return false;
        }
        return true;
    }
    void remove(unsigned index){
        if(index>=count)return;
        for(unsigned i=index+1;i<count;++i)entries[i-1]=entries[i];
        clear(&entries[--count],sizeof(entries[0]));
    }
    bool save(WifiPrivateProfile p){
        if(!p.row.length||p.row.length>32)return false;
        p.row.automatic=1;
        for(unsigned i=0;i<count;++i)if(same(p.row,entries[i].row)){
            p.row.automatic=entries[i].row.automatic;
            remove(i);break;
        }
        if(count>=WIFI_PROFILE_LIMIT){clear(&p,sizeof(p));return false;}
        for(unsigned i=count;i;--i)entries[i]=entries[i-1];
        entries[0]=p;++count;clear(&p,sizeof(p));return true;
    }
};
extern "C" int wifi_box(int,const uint8_t*,const uint8_t*,const uint8_t*,uint8_t*,unsigned,uint8_t*);
struct Box {
    uint8_t nonce[12],cipher[sizeof(Profiles)],tag[16];
    bool open(const uint8_t* key,Profiles& result){
        if(!wifi_box(0,key,nonce,cipher,(uint8_t*)&result,sizeof(result),tag)&&result.valid())return true;
        clear(&result,sizeof(result));return false;
    }
    bool seal(const uint8_t* key,const Profiles& input){
        return input.valid()&&!wifi_box(1,key,nonce,(const uint8_t*)&input,cipher,sizeof(input),tag);
    }
};
}
