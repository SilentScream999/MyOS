#ifndef WYZAR_WIFI_HANDSHAKE_H
#define WYZAR_WIFI_HANDSHAKE_H
#include "crypto.h"
#include "src/net/wifi_scan.h"
// Initial WPA2-PSK/CCMP four-way handshake. Wire conventions were checked
// against BSD-licensed hostap; see PROTOCOL-NOTICES.txt. No driver or network
// link is activated by this class. Ongoing mode retains the PMK only in RAM
// for AP-initiated pairwise renewal and validates encrypted GTK updates.
namespace native_wifi {
inline unsigned be16(const uint8_t* p){return ((unsigned)p[0]<<8)|p[1];}
inline uint64_t be64(const uint8_t* p){uint64_t n=0;for(unsigned i=0;i<8;++i)n=(n<<8)|p[i];return n;}
inline void put16(uint8_t* p,unsigned n){p[0]=n>>8;p[1]=n;}
inline void put64(uint8_t* p,uint64_t n){for(unsigned i=0;i<8;++i)p[i]=(uint8_t)(n>>((7-i)*8));}
template<unsigned N> struct PrivateBytes {uint8_t data[N]{};~PrivateBytes(){erase(data,N);}};
struct PendingWifiKeys {uint8_t pairwise[16]{},group[16]{};unsigned group_index=0;uint64_t group_receive_pn=0;};
class Handshake {
public:
    enum State {Idle,WaitingM1,WaitingM3,AwaitingKeyInstall,Established,Failed};
    enum Result {Ignored,ReplyReady,InstallKeys,Aborted};
    enum Error {None,InvalidFrame,WrongPeer,Replay,InvalidMic,InvalidNonce,InvalidKeyData,Unsupported,EntropyFailure,CryptoFailure,Timeout,InstallFailure};
private:
    uint8_t pmk[32]{},ptk[48]{},ap[6]{},station[6]{},anonce[32]{},snonce[32]{};
    uint8_t ap_rsn[258]{},reply_bytes[512]{};unsigned ap_rsn_bytes=0,reply_length=0;
    uint64_t replay=0,expires=0;State state_=Idle;Error error_=None;PendingWifiKeys keys_{};
    bool ongoing=false,group_update=false;
    static bool unicast(const uint8_t* p){unsigned any=0;for(unsigned i=0;i<6;++i)any|=p[i];return any&&!(p[0]&1);}
    Result ignore(Error why){error_=why;return Ignored;}
    Result fail(Error why){clear();state_=Failed;error_=why;return Aborted;}
    bool reply(const uint8_t* incoming,unsigned info,bool second){
        erase(reply_bytes,sizeof(reply_bytes));unsigned data_bytes=second?22:0;reply_length=99+data_bytes;
        reply_bytes[0]=incoming[0];reply_bytes[1]=3;put16(reply_bytes+2,95+data_bytes);reply_bytes[4]=2;
        put16(reply_bytes+5,info);put64(reply_bytes+9,be64(incoming+9));
        if(second){
            for(unsigned i=0;i<32;++i)reply_bytes[17+i]=snonce[i];
            // Negotiate exactly CCMP group/pairwise and PSK, no mandatory MFP.
            const uint8_t rsn[22]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};
            for(unsigned i=0;i<22;++i)reply_bytes[99+i]=rsn[i];put16(reply_bytes+97,22);
        }
        uint8_t mic[16]{};bool good=eapol_mic(ptk,reply_bytes,reply_length,mic);
        if(good)for(unsigned i=0;i<16;++i)reply_bytes[81+i]=mic[i];erase(mic,sizeof(mic));return good;
    }
    bool extract_keys(const uint8_t* bytes,unsigned length,PendingWifiKeys& next,bool require_rsn=true){
        bool rsn=false,gtk=false;
        for(unsigned at=0;at<length;){
            if(bytes[at]==221){bool padding=true;for(unsigned j=at+1;j<length;++j)padding&=!bytes[j];if(padding)break;}
            if(length-at<2)return false;unsigned kind=bytes[at],size=bytes[at+1];at+=2;if(size>length-at)return false;
            const uint8_t* p=bytes+at;at+=size;
            if(kind==48){
                if(rsn||size+2!=ap_rsn_bytes||!equal_secret(p-2,ap_rsn,ap_rsn_bytes))return false;rsn=true;
            }else if(kind==221&&size>=4&&p[0]==0&&p[1]==15&&p[2]==172&&p[3]==1){
                if(gtk||size!=22||(p[4]&0xf8)||p[5])return false;gtk=true;next.group_index=p[4]&3;
                for(unsigned i=0;i<16;++i)next.group[i]=p[6+i];
            }
        }
        return (!require_rsn||rsn)&&gtk;
    }
public:
    Handshake()=default;Handshake(const Handshake&)=delete;Handshake& operator=(const Handshake&)=delete;
    ~Handshake(){clear();}
    void clear(){
        erase(pmk,sizeof(pmk));erase(ptk,sizeof(ptk));erase(ap,sizeof(ap));erase(station,sizeof(station));
        erase(anonce,sizeof(anonce));erase(snonce,sizeof(snonce));erase(ap_rsn,sizeof(ap_rsn));erase(reply_bytes,sizeof(reply_bytes));erase(&keys_,sizeof(keys_));
        ap_rsn_bytes=reply_length=0;replay=expires=0;state_=Idle;error_=None;ongoing=group_update=false;
    }
    State state()const{return state_;}Error error()const{return error_;}
    bool begin(const uint8_t next_pmk[32],const uint8_t peer[6],const uint8_t local[6],const uint8_t* advertised_rsn,unsigned rsn_bytes,uint64_t now,bool persistent=false){
        clear();net::wifi::Security security;
        if(!next_pmk||!peer||!local||!advertised_rsn||rsn_bytes<2||rsn_bytes>258||advertised_rsn[0]!=48||
           advertised_rsn[1]!=rsn_bytes-2||!net::wifi::rsn(advertised_rsn+2,rsn_bytes-2,security)||security!=net::wifi::Security::wpa2_ccmp||
           !unicast(peer)||!unicast(local)||equal_secret(peer,local,6)||now>UINT64_MAX-10000){fail(Unsupported);return false;}
        for(unsigned i=0;i<32;++i)pmk[i]=next_pmk[i];for(unsigned i=0;i<6;++i){ap[i]=peer[i];station[i]=local[i];}
        for(unsigned i=0;i<rsn_bytes;++i)ap_rsn[i]=advertised_rsn[i];ap_rsn_bytes=rsn_bytes;expires=now+10000;state_=WaitingM1;ongoing=persistent;return true;
    }
    Result tick(uint64_t now){return (state_==WaitingM1||state_==WaitingM3||state_==AwaitingKeyInstall)&&now>=expires?fail(Timeout):Ignored;}
    const uint8_t* outbound(unsigned& bytes)const{
        bytes=(state_==WaitingM3||state_==Established)?reply_length:0;return bytes?reply_bytes:nullptr;
    }
    const PendingWifiKeys* pending_keys()const{return state_==AwaitingKeyInstall?&keys_:nullptr;}
    bool group_only()const{return group_update;}
    bool confirm_keys(bool installed){
        if(state_!=AwaitingKeyInstall)return false;
        if(!installed){fail(InstallFailure);return false;}
        if(!ongoing)erase(pmk,sizeof(pmk));state_=Established;return true;
    }
    Result receive(const uint8_t source[6],const uint8_t* input,unsigned bytes,uint64_t now){
        if(state_==Idle||state_==Failed)return Ignored;
        if(tick(now)==Aborted)return Aborted;
        if(!source||!equal_secret(source,ap,6))return ignore(WrongPeer);
        if(!input||bytes<99||bytes>1024||(input[0]!=1&&input[0]!=2)||input[1]!=3||be16(input+2)!=bytes-4||input[4]!=2||be16(input+97)!=bytes-99||be16(input+7)!=16)return ignore(InvalidFrame);
        unsigned info=be16(input+5);uint64_t counter=be64(input+9);
        if((info&7)!=2)return ignore(Unsupported);
        if(ongoing&&state_==Established&&info==0x1382){
            if(counter<replay)return ignore(Replay);
            if(counter==replay&&!group_update)return ignore(Replay);
            uint8_t mic[16]{};bool valid=eapol_mic(ptk,input,bytes,mic)&&equal_secret(mic,input+81,16);erase(mic,16);
            if(!valid)return ignore(InvalidMic);
            PrivateBytes<512> decoded;unsigned length=0;PendingWifiKeys next{};
            if(input[71]||input[72]||!unwrap_key_data(ptk+16,input+99,bytes-99,decoded.data,512,length)||!extract_keys(decoded.data,length,next,false)){erase(&next,sizeof(next));return fail(InvalidKeyData);}
            for(unsigned i=0;i<16;++i)next.pairwise[i]=keys_.pairwise[i];
            for(unsigned i=0;i<6;++i)next.group_receive_pn|=(uint64_t)input[65+i]<<(i*8);
            bool same=equal_secret(next.group,keys_.group,16)&&next.group_index==keys_.group_index;
            if(counter==replay&&!same){erase(&next,sizeof(next));return ignore(Replay);}
            bool duplicate=counter==replay;replay=counter;group_update=true;
            if(!reply(input,0x0302,false)){erase(&next,sizeof(next));return fail(CryptoFailure);}
            if(same&&duplicate){erase(&next,sizeof(next));return ReplyReady;}
            keys_=next;erase(&next,sizeof(next));expires=now+10000;state_=AwaitingKeyInstall;return InstallKeys;
        }
        if(info==0x008a){ // M1: pairwise, ACK, descriptor v2; no MIC.
            if(state_==Established){
                if(!ongoing)return ignore(Unsupported);if(counter<=replay)return ignore(Replay);
                if(equal_secret(input+17,anonce,32))return ignore(InvalidNonce);
                state_=WaitingM1;expires=now+10000;group_update=false;
            }
            if(state_==AwaitingKeyInstall)return ignore(Unsupported);
            if(state_==WaitingM3){
                if(counter<replay)return ignore(Replay);
                if(counter==replay){
                    if(!equal_secret(input+17,anonce,32))return ignore(InvalidNonce);
                    return reply(input,0x010a,true)?ReplyReady:fail(CryptoFailure);
                }
            }
            unsigned any=0;for(unsigned i=0;i<32;++i)any|=input[17+i];if(!any)return ignore(InvalidNonce);
            if(psa_generate_random(snonce,32)!=PSA_SUCCESS)return fail(EntropyFailure);
            for(unsigned i=0;i<32;++i)anonce[i]=input[17+i];replay=counter;
            if(!derive_ptk(pmk,ap,station,anonce,snonce,ptk)||!reply(input,0x010a,true))return fail(CryptoFailure);
            state_=WaitingM3;error_=None;return ReplyReady;
        }
        if(info!=0x13ca||(state_!=WaitingM3&&state_!=Established))return ignore(Unsupported);
        if(counter<replay||(state_==WaitingM3&&counter==replay))return ignore(Replay);
        if(!equal_secret(input+17,anonce,32))return ignore(InvalidNonce);
        uint8_t mic[16]{};bool valid=eapol_mic(ptk,input,bytes,mic)&&equal_secret(mic,input+81,16);erase(mic,sizeof(mic));
        if(!valid)return ignore(InvalidMic);
        PrivateBytes<512> decoded;unsigned length=0;PendingWifiKeys next{};
        if(!unwrap_key_data(ptk+16,input+99,bytes-99,decoded.data,512,length)||!extract_keys(decoded.data,length,next)){erase(&next,sizeof(next));return fail(InvalidKeyData);}
        for(unsigned i=0;i<16;++i)next.pairwise[i]=ptk[32+i];
        if(input[71]||input[72]){erase(&next,sizeof(next));return fail(InvalidKeyData);}
        for(unsigned i=0;i<6;++i)next.group_receive_pn|=(uint64_t)input[65+i]<<(i*8);
        bool existing=state_==Established;
        if(existing&&(!equal_secret(next.group,keys_.group,16)||next.group_index!=keys_.group_index)){erase(&next,sizeof(next));return fail(Unsupported);}
        replay=counter;if(!reply(input,0x030a,false)){erase(&next,sizeof(next));return fail(CryptoFailure);}
        if(!existing)keys_=next;erase(&next,sizeof(next));error_=None;
        if(existing)return ReplyReady; // authenticated retransmission, never reinstall/reset PNs.
        state_=AwaitingKeyInstall;return InstallKeys;
    }
};
}
#endif
