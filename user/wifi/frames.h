#ifndef WYZAR_WIFI_FRAMES_H
#define WYZAR_WIFI_FRAMES_H
#include "handshake.h"
namespace native_wifi {
// Software CCMP for ordinary three-address managed-station data. Fragmentation,
// A-MSDU, four-address bridging, HT control and hardware crypto are unsupported.
// Buffers must not overlap. Callers must clear this context on disconnect/Sleep.
class Frames {
    uint8_t ap[6]{},station[6]{};unsigned group_index=0,sequence=0;bool ready=false;
    CcmpKey pairwise,group; // current group key; previous index retained below
    CcmpKey previous_group,previous_pairwise;unsigned previous_index=4;
    static bool address(const uint8_t* a,const uint8_t* b){return equal_secret(a,b,6);}
    static unsigned aad(const uint8_t* frame,bool qos,uint8_t output[24]){
        output[0]=frame[0]&0x8f;output[1]=frame[1]&0xc7;
        for(unsigned i=0;i<18;++i)output[2+i]=frame[4+i];output[20]=frame[22]&15;output[21]=0;
        if(qos){output[22]=frame[24]&15;output[23]=0;return 24;}return 22;
    }
public:
    ~Frames(){clear();}
    void clear(){pairwise.clear();group.clear();previous_group.clear();previous_pairwise.clear();previous_index=4;erase(ap,6);erase(station,6);group_index=sequence=0;ready=false;}
    bool activate(const PendingWifiKeys& keys,const uint8_t peer[6],const uint8_t local[6]){
        if(ready||!peer||!local||(peer[0]&1)||(local[0]&1)||keys.group_index>3||keys.group_receive_pn>0xffffffffffffull)return false;
        unsigned any_peer=0,any_local=0;for(unsigned i=0;i<6;++i){any_peer|=peer[i];any_local|=local[i];}
        if(!any_peer||!any_local||address(peer,local))return false;
        if(!pairwise.install(keys.pairwise)||!group.install(keys.group)){clear();return false;}
        for(unsigned i=0;i<6;++i){ap[i]=peer[i];station[i]=local[i];}
        for(unsigned i=0;i<17;++i)group.receive[i]=keys.group_receive_pn;
        group_index=keys.group_index;ready=true;return true;
    }
    bool active()const{return ready;}
    bool renew(const PendingWifiKeys& keys,bool group_only){
        if(!ready||keys.group_index>3||keys.group_receive_pn>0xffffffffffffull)return false;
        if(!group_only&&!equal_secret(pairwise.tk,keys.pairwise,16)){
            if(previous_pairwise.installed&&equal_secret(previous_pairwise.tk,keys.pairwise,16))return false;
            previous_pairwise.clear();if(!previous_pairwise.install(pairwise.tk))return false;
            for(unsigned i=0;i<17;++i)previous_pairwise.receive[i]=pairwise.receive[i];
            if(!pairwise.install(keys.pairwise))return false;
        }
        bool same=equal_secret(group.tk,keys.group,16);
        if(same){if(keys.group_index!=group_index)return false;for(unsigned i=0;i<17;++i)if(group.receive[i]<keys.group_receive_pn)group.receive[i]=keys.group_receive_pn;return true;} // Never reset PNs on reinstall.
        if(previous_group.installed&&equal_secret(previous_group.tk,keys.group,16))return false;
        previous_group.clear();if(!previous_group.install(group.tk))return false;
        for(unsigned i=0;i<17;++i)previous_group.receive[i]=group.receive[i];previous_index=group_index;
        if(!group.install(keys.group))return false;group_index=keys.group_index;
        for(unsigned i=0;i<17;++i)group.receive[i]=keys.group_receive_pn;return true;
    }
    bool transmit(const uint8_t* ethernet,unsigned bytes,uint8_t* output,unsigned capacity,unsigned& written){
        written=0;if(!ready||!ethernet||bytes<14||bytes>1514||!output||capacity<bytes+34||!address(ethernet+6,station)||be16(ethernet+12)<1536)return false;
        PrivateBytes<1508> payload;PrivateBytes<24> associated;
        for(unsigned i=0;i<24;++i)output[i]=0;output[0]=8;output[1]=0x41;
        for(unsigned i=0;i<6;++i){output[4+i]=ap[i];output[10+i]=station[i];output[16+i]=ethernet[i];}
        unsigned seq=sequence++&4095;output[22]=(uint8_t)(seq<<4);output[23]=seq>>4;
        unsigned associated_bytes=aad(output,false,associated.data);
        const uint8_t snap[6]={0xaa,0xaa,3,0,0,0};for(unsigned i=0;i<6;++i)payload.data[i]=snap[i];
        payload.data[6]=ethernet[12];payload.data[7]=ethernet[13];for(unsigned i=14;i<bytes;++i)payload.data[i-6]=ethernet[i];
        unsigned cipher_bytes=0;uint64_t pn=0;
        if(!pairwise.encrypt(station,16,associated.data,associated_bytes,payload.data,bytes-6,output+32,capacity-32,cipher_bytes,pn)){erase(output,capacity);return false;}
        output[24]=pn;output[25]=pn>>8;output[26]=0;output[27]=0x20;
        for(unsigned i=0;i<4;++i)output[28+i]=(uint8_t)(pn>>((i+2)*8));written=32+cipher_bytes;return true;
    }
    bool receive(const uint8_t* input,unsigned bytes,uint8_t* ethernet,unsigned capacity,unsigned& written){
        written=0;if(ethernet)erase(ethernet,capacity);
        if(!ready||!input||bytes<48||bytes>1562||!ethernet||capacity<14)return false;
        bool qos=input[0]==0x88;unsigned header=qos?26:24;
        if((input[0]!=8&&!qos)||(input[1]&0xc7)!=0x42||(input[22]&15)||!address(input+10,ap))return false;
        if(qos&&(input[24]&0x80))return false;
        bool multicast=input[4]&1;
        if(!multicast&&!address(input+4,station))return false;
        unsigned any=0;for(unsigned i=0;i<6;++i)any|=input[16+i];if(!any||(input[16]&1))return false;
        const uint8_t* ccmp=input+header;unsigned key_index=ccmp[3]>>6;
        if(ccmp[2]||(ccmp[3]&63)!=0x20||(!multicast&&key_index)||(multicast&&key_index!=group_index&&key_index!=previous_index))return false;
        uint64_t pn=ccmp[0]|((uint64_t)ccmp[1]<<8);for(unsigned i=0;i<4;++i)pn|=(uint64_t)ccmp[4+i]<<((i+2)*8);
        PrivateBytes<24> associated;PrivateBytes<1508> payload;unsigned plain_bytes=0;
        unsigned associated_bytes=aad(input,qos,associated.data),tid=qos?input[24]&15:16;
        CcmpKey& key=multicast?(key_index==group_index?group:previous_group):pairwise;
        bool old_pairwise=false;
        if(!key.decrypt(ap,tid,pn,associated.data,associated_bytes,ccmp+8,bytes-header-8,payload.data,1508,plain_bytes)){
            if(multicast||!previous_pairwise.installed||!previous_pairwise.decrypt(ap,tid,pn,associated.data,associated_bytes,ccmp+8,bytes-header-8,payload.data,1508,plain_bytes))return false;
            old_pairwise=true;
        }
        const uint8_t snap[6]={0xaa,0xaa,3,0,0,0};
        if(plain_bytes<8||plain_bytes+6>capacity||be16(payload.data+6)<1536||!equal_secret(payload.data,snap,6)||(old_pairwise&&be16(payload.data+6)!=0x888e))return false;
        for(unsigned i=0;i<6;++i){ethernet[i]=input[4+i];ethernet[6+i]=input[16+i];}
        ethernet[12]=payload.data[6];ethernet[13]=payload.data[7];for(unsigned i=8;i<plain_bytes;++i)ethernet[6+i]=payload.data[i];written=plain_bytes+6;return true;
    }
};
}
#endif
