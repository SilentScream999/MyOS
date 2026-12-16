#ifndef WYZAR_WIFI_SESSION_H
#define WYZAR_WIFI_SESSION_H
#include "../core/network_abi.h"
namespace net::wifi {
inline void private_clear(void* destination,unsigned bytes){for(unsigned i=0;i<bytes;++i)((volatile uint8_t*)destination)[i]=0;}
inline unsigned eapol_word(const uint8_t* p){return ((unsigned)p[0]<<8)|p[1];}
inline bool eapol_key(const uint8_t* p,unsigned bytes){
    return p&&bytes>=99&&bytes<=1024&&(p[0]==1||p[0]==2)&&p[1]==3&&eapol_word(p+2)==bytes-4&&p[4]==2&&eapol_word(p+97)==bytes-99;
}
// Caller serializes access. Eight RX slots and one pending TX are private to the
// requesting process; no key or passphrase is ever passed to this kernel class.
struct Session {
    struct Packet {unsigned bytes=0;uint8_t data[1024]{};};
    Packet rx[8]{},tx{};unsigned first=0,count=0,received=0,acked=0,submitted=0,m4_sequence=0;
    uint32_t owner=0,generation=0,state=NET_WIFI_SESSION_IDLE,error=0;
    uint8_t local_address[6]{};bool confirmed=false,persistent=false;
    void wipe(){private_clear(rx,sizeof(rx));private_clear(&tx,sizeof(tx));private_clear(local_address,6);first=count=0;}
    void begin(uint32_t pid,uint32_t epoch){wipe();owner=pid;generation=epoch;state=NET_WIFI_SESSION_SELECTING;error=received=acked=submitted=m4_sequence=0;confirmed=persistent=false;}
    void finish(bool good,unsigned why){wipe();state=good?NET_WIFI_SESSION_FINISHED:NET_WIFI_SESSION_FAILED;error=why;}
    int allowed(uint32_t pid,unsigned epoch)const{
        if(!owner||state==NET_WIFI_SESSION_IDLE)return -3;
        if(owner!=pid)return -2;if(epoch!=generation)return -6;return 0;
    }
    int push_rx(const uint8_t* p,unsigned bytes){
        if(!eapol_key(p,bytes)||eapol_word(p+7)!=16)return 0;
        unsigned info=eapol_word(p+5);if(info!=0x008a&&info!=0x13ca&&!(persistent&&info==0x1382))return 0;
        if(count==8)return -1;
        Packet& packet=rx[(first+count)&7];packet.bytes=bytes;for(unsigned i=0;i<bytes;++i)packet.data[i]=p[i];++count;++received;return 1;
    }
    int pop_rx(uint32_t pid,NetworkWifiEapol& result){
        if(result.version!=1||result.reserved)return -1;int access=allowed(pid,result.generation);if(access)return access;
        if(state!=NET_WIFI_SESSION_RUNNING&&!(persistent&&state==NET_WIFI_SESSION_NETWORKING))return -3;
        if(!count){result.length=0;private_clear(result.data,1024);return 0;}
        Packet& packet=rx[first];result.length=packet.bytes;private_clear(result.data,1024);
        for(unsigned i=0;i<packet.bytes;++i)result.data[i]=packet.data[i];private_clear(&packet,sizeof(packet));first=(first+1)&7;--count;return 1;
    }
    int push_tx(uint32_t pid,const NetworkWifiEapol& request){
        if(request.version!=1||request.reserved||!eapol_key(request.data,request.length))return -1;
        int access=allowed(pid,request.generation);if(access)return access;if(state!=NET_WIFI_SESSION_RUNNING||confirmed)return -3;
        if(tx.bytes||submitted!=acked)return -2;if(submitted>=32)return -5;
        unsigned info=eapol_word(request.data+5);
        if(eapol_word(request.data+7)||(info!=0x010a&&info!=0x030a))return -1;
        // Only the exact negotiated PSK/CCMP RSN in M2, or an empty M4. This
        // interface cannot inject arbitrary data/management frames on the radio.
        const uint8_t rsn[22]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};
        if(info==0x010a){if(m4_sequence||request.length!=121)return -1;for(unsigned i=0;i<22;++i)if(request.data[99+i]!=rsn[i])return -1;}
        else if(!acked||request.length!=99)return -1;
        tx.bytes=request.length;for(unsigned i=0;i<tx.bytes;++i)tx.data[i]=request.data[i];++submitted;if(info==0x030a)m4_sequence=submitted;return 0;
    }
    int done(uint32_t pid){
        if(!owner||state!=NET_WIFI_SESSION_RUNNING)return -3;if(owner!=pid)return -2;
        if(!m4_sequence||m4_sequence!=acked||submitted!=acked||tx.bytes)return -2;confirmed=true;return 0;
    }
};
static_assert(sizeof(NetworkWifiSessionInfo)==300&&sizeof(NetworkWifiEapol)==1040);
}
#endif
