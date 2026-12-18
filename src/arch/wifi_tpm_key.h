#pragma once
#include <stdint.h>
namespace wifi_tpm {
inline void wipe(void* p,unsigned n){while(n)((volatile uint8_t*)p)[--n]=0;}
struct Wire {
    uint8_t bytes[1024]{};
    unsigned n=0;
    void put(unsigned v,unsigned size=4){while(size)bytes[n++]=v>>(8*--size);}
    void blob(const uint8_t* data,unsigned size){
        put(size,2);
        for(unsigned i=0;i<size;++i)bytes[n++]=data[i];
    }
    void begin(unsigned cc,bool session=false){
        n=0;put(session?0x8002:0x8001,2);put(0);put(cc);
    }
    void auth(unsigned handle){put(9);put(handle);put(0,2);put(1,1);put(0,2);}
    unsigned word(unsigned i)const{
        return uint32_t(bytes[i])<<24|uint32_t(bytes[i+1])<<16|uint32_t(bytes[i+2])<<8|bytes[i+3];
    }
    ~Wire(){wipe(bytes,sizeof(bytes));}
};
// A fresh policy session and transient primary on every boot. No EvictControl,
// NV indices, hierarchy changes or persistent TPM state. Only empty owner
// authorization is supported. Never fall back to a password on the child.
template<class Submit> bool derive(Submit submit,unsigned alg,const uint8_t* nonce,uint8_t* key,uint32_t* error=nullptr){
    wipe(key,32);
    if(alg!=4&&alg!=11)return false;
    Wire q,r;
    auto send=[&](unsigned minimum){
        unsigned len=q.n;q.n=2;q.put(len);
        wipe(r.bytes,sizeof(r.bytes));
        return submit(q.bytes,len,r.bytes,sizeof(r.bytes))&&r.bytes[0]==0x80&&
            r.bytes[1]==q.bytes[1]&&!r.word(6)&&r.word(2)>=minimum&&r.word(2)<=sizeof(r.bytes);
    };
    constexpr unsigned null=0x40000007;
    // Don't attempt empty owner auth on a provisioned Windows hierarchy.
    q.begin(0x17a);q.put(6);q.put(0x200);q.put(1);
    if(!send(27)||r.word(11)!=6||r.word(15)!=1||r.word(19)!=0x200)return false;
    if(r.word(23)&1){if(error)*error=3;return false;}
    q.begin(0x176);q.put(null);q.put(null);q.blob(nonce,32);q.put(0,2);
    q.put(1,1);q.put(0x10,2);q.put(11,2);
    if(!send(16)||r.bytes[10]!=3)return false;
    unsigned session=r.word(10),primary=0;
    auto run=[&](){
        q.begin(0x17f);q.put(session);q.put(0,2);q.put(1);q.put(alg,2);
        q.put(3,1);q.put(0x91,1);q.put(0,2);
        if(!send(10))return false;
        q.begin(0x189);q.put(session);
        if(!send(44)||r.word(2)!=44||r.bytes[10]||r.bytes[11]!=32)return false;
        Wire pub;
        pub.put(8,2);pub.put(11,2);pub.put(0x40432); // fixedTPM, fixedParent, origin, noDA, sign
        pub.blob(r.bytes+12,32);pub.put(5,2);pub.put(11,2);
        pub.blob(r.bytes+12,32);
        q.begin(0x131,true);q.put(0x40000001);q.auth(0x40000009);
        q.put(4,2);q.put(0);q.blob(pub.bytes,pub.n);q.put(0,2);q.put(0);
        if(!send(18)||r.bytes[10]!=0x80)return false;
        primary=r.word(10);
        constexpr uint8_t label[]="WyzarOS Wi-Fi profiles v1";
        q.begin(0x155,true);q.put(primary);q.auth(session);q.blob(label,sizeof(label)-1);q.put(11,2);
        if(!send(48)||r.word(10)!=34||r.bytes[14]||r.bytes[15]!=32)return false;
        for(unsigned i=0;i<32;++i)key[i]=r.bytes[16+i];
        return true;
    };
    bool ok=run();
    if(primary){q.begin(0x165);q.put(primary);if(!send(10))ok=false;}
    q.begin(0x165);q.put(session);if(!send(10))ok=false;
    if(!ok)wipe(key,32);
    return ok;
}
}
