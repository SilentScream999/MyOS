#ifndef WYZAR_WIFI_SCAN_H
#define WYZAR_WIFI_SCAN_H
#include <stdint.h>
#include <stddef.h>
// Private, bounded beacon/probe-response data. This header does not authorize
// RF activity, publish identifiers or perform authentication/cryptography.
namespace net::wifi {
inline unsigned word(const uint8_t* p){return p[0]|((unsigned)p[1]<<8);}
enum class Security:uint8_t {open,legacy,other_rsn,wpa2_ccmp,management_protection_required};
struct Bss {
    uint8_t bssid[6]{},ssid[32]{};unsigned ssid_length=0,channel=0;
    int signal_dbm=0;uint16_t capabilities=0;Security security=Security::open;
    bool hidden=true;uint64_t seen_ms=0;
};
inline bool suite(const uint8_t* p,unsigned type){return p[0]==0&&p[1]==15&&p[2]==172&&p[3]==type;}
inline bool rsn(const uint8_t* p,unsigned bytes,Security& security){
    if(!p||bytes<8||word(p)!=1)return false;
    bool group=suite(p+2,4);p+=6;bytes-=6;
    unsigned count=word(p);p+=2;bytes-=2;if(!count||count>8||count>bytes/4)return false;
    bool pairwise=false;for(unsigned i=0;i<count;++i)pairwise|=suite(p+i*4,4);p+=count*4;bytes-=count*4;
    if(bytes<2)return false;count=word(p);p+=2;bytes-=2;
    if(!count||count>8||count>bytes/4)return false;
    bool personal=false;for(unsigned i=0;i<count;++i)personal|=suite(p+i*4,2);p+=count*4;bytes-=count*4;
    unsigned capabilities=0;
    if(bytes){if(bytes<2)return false;capabilities=word(p);p+=2;bytes-=2;}
    if((capabilities&64)&&!(capabilities&128))return false;
    if(bytes){
        if(bytes<2)return false;count=word(p);p+=2;bytes-=2;
        if(count>16||count>bytes/16)return false;p+=count*16;bytes-=count*16;
        if(bytes&&bytes!=4)return false;
    }
    security=capabilities&64?Security::management_protection_required:
        group&&pairwise&&personal&&!(capabilities&(2|2048))?Security::wpa2_ccmp:Security::other_rsn;
    return true;
}
// Input is a complete management MPDU after the backend validates RX status/CRC
// and removes any FCS. The trusted radio channel is supplied by that backend.
inline bool parse_beacon(const uint8_t* frame,unsigned bytes,unsigned radio_channel,int signal_dbm,Bss& result){
    result={};if(!frame||bytes<36||bytes>4096||!radio_channel||radio_channel>181)return false;
    unsigned control=word(frame),subtype=control&0xfc;
    if((control&3)||(subtype!=0x80&&subtype!=0x50)||(control&0xc700)||(word(frame+22)&15))return false;
    unsigned any=0;for(unsigned i=0;i<6;++i){any|=frame[16+i];if(frame[10+i]!=frame[16+i])return false;}
    if(!any||(frame[16]&1)||!word(frame+32))return false;
    unsigned capabilities=word(frame+34);if(!(capabilities&1)||(capabilities&2))return false;
    bool ssid=false,rsn_seen=false,ds=false,ht=false;unsigned channel=radio_channel,ies=0;
    result.security=capabilities&16?Security::legacy:Security::open;
    for(unsigned at=36;at<bytes;){
        if(++ies>128||bytes-at<2)return false;
        unsigned kind=frame[at],length=frame[at+1];at+=2;if(length>bytes-at)return false;
        const uint8_t* p=frame+at;at+=length;
        if(kind==0){
            if(ssid||length>32)return false;ssid=true;result.ssid_length=length;
            for(unsigned i=0;i<length;++i){result.ssid[i]=p[i];if(p[i])result.hidden=false;}
        }else if(kind==48){
            if(rsn_seen||!(capabilities&16)||!rsn(p,length,result.security))return false;rsn_seen=true;
        }else if(kind==3){
            if(ds||length!=1||!p[0]||p[0]>14||p[0]!=radio_channel)return false;ds=true;channel=p[0];
        }else if(kind==61){
            if(ht||length<22||p[0]!=radio_channel)return false;ht=true;channel=p[0];
        }
    }
    if(!ssid)return false;
    for(unsigned i=0;i<6;++i)result.bssid[i]=frame[16+i];
    result.channel=channel;result.capabilities=capabilities;
    result.signal_dbm=signal_dbm>0?0:signal_dbm<-127?-127:signal_dbm;return true;
}
// Display only: preserve raw SSID bytes for exact matching, escape controls and
// non-ASCII bytes before handing a label to a terminal or simple native widget.
inline unsigned display_ssid(const Bss& bss,char* output,unsigned capacity){
    if(!output||!capacity)return 0;unsigned used=0;const char* hex="0123456789abcdef";
    for(unsigned i=0;i<bss.ssid_length&&i<32;++i){unsigned c=bss.ssid[i];
        if(c>=32&&c<127&&c!='\\'){if(used+1>=capacity)break;output[used++]=c;}
        else{if(used+4>=capacity)break;output[used++]='\\';output[used++]='x';output[used++]=hex[c>>4];output[used++]=hex[c&15];}
    }
    output[used]=0;return used;
}
struct ScanTable {
    static constexpr unsigned maximum=32;
    Bss entries[maximum]{};unsigned count=0,generation=1;
    void changed(){if(!++generation)++generation;}
    bool observe(const uint8_t* frame,unsigned bytes,unsigned channel,int signal_dbm,uint64_t now_ms){
        Bss candidate;if(!parse_beacon(frame,bytes,channel,signal_dbm,candidate))return false;
        candidate.seen_ms=now_ms;unsigned slot=count;
        for(unsigned i=0;i<count;++i){bool same=true;for(unsigned j=0;j<6;++j)same&=entries[i].bssid[j]==candidate.bssid[j];if(same){slot=i;break;}}
        if(slot==count){
            if(count<maximum)++count;
            else{slot=0;for(unsigned i=1;i<count;++i)if(entries[i].seen_ms<entries[slot].seen_ms)slot=i;}
        }else if(candidate.hidden&&!entries[slot].hidden){
            candidate.ssid_length=entries[slot].ssid_length;candidate.hidden=false;
            for(unsigned i=0;i<32;++i)candidate.ssid[i]=entries[slot].ssid[i];
        }
        entries[slot]=candidate;changed();return true;
    }
    void expire(uint64_t now_ms,uint64_t maximum_age_ms=30000){
        for(unsigned i=0;i<count;){
            if(now_ms<entries[i].seen_ms||now_ms-entries[i].seen_ms>maximum_age_ms){
                entries[i]=entries[--count];entries[count]={};changed();
            }else ++i;
        }
    }
    void clear(){
        for(unsigned i=0;i<sizeof(entries);++i)((volatile uint8_t*)entries)[i]=0;
        count=0;changed();
    }
};
}
#endif
