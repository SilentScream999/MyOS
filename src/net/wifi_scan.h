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
    bool hidden=true;uint64_t seen_ms=0,timing_ms=0;uint16_t advertised_country=0,beacon_interval=0;
    uint8_t rates[12]{},rate_count=0,dtim_period=0,dtim_count=0,rsn_ie[258]{};unsigned rsn_bytes=0;
    bool unsupported_basic_rate=false,initial_join_allowed=false,advertises_indoor=false;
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
    result.beacon_interval=word(frame+32);
    bool ssid=false,rsn_seen=false,ds=false,ht=false,country_seen=false;unsigned channel=radio_channel,ies=0;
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
            result.rsn_ie[0]=48;result.rsn_ie[1]=length;for(unsigned i=0;i<length;++i)result.rsn_ie[2+i]=p[i];result.rsn_bytes=length+2;
        }else if(kind==1||kind==50){
            const uint8_t known[12]={2,4,11,22,12,18,24,36,48,72,96,108};
            if(!length||(kind==1&&length>8))result.unsupported_basic_rate=true;
            for(unsigned i=0;i<length;++i){bool supported=false;for(unsigned j=radio_channel>14?4:0;j<12;++j)supported|=(p[i]&127)==known[j];
                if(!supported){if(p[i]&128)result.unsupported_basic_rate=true;continue;}
                unsigned at=0;while(at<result.rate_count&&(result.rates[at]&127)!=(p[i]&127))++at;
                if(at<result.rate_count)result.rates[at]|=p[i]&128;
                else if(result.rate_count<12)result.rates[result.rate_count++]=p[i];
            }
        }else if(kind==5){
            if(length>=4&&p[1]&&p[0]<p[1]){result.dtim_count=p[0];result.dtim_period=p[1];}
        }else if(kind==3){
            if(ds||length!=1||!p[0]||p[0]!=radio_channel)return false;ds=true;channel=p[0];
        }else if(kind==7){
            // Diagnostic only: an AP's unauthenticated Country IE never grants
            // transmission permission or becomes a firmware MCC source.
            if(country_seen){result.advertised_country=0;result.advertises_indoor=false;continue;}country_seen=true;
            bool letters=length>=6&&p[0]>='A'&&p[0]<='Z'&&p[1]>='A'&&p[1]<='Z';
            bool padding=length>=6&&((length-3)%3==0||((length-3)%3==1&&!p[length-1]));
            if(letters&&padding&&(p[2]==' '||p[2]=='I'||p[2]=='O')&&!(p[0]=='Z'&&p[1]=='Z')){
                result.advertised_country=(uint16_t)((p[0]<<8)|p[1]);
                result.advertises_indoor=p[2]=='I';
            }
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
        candidate.seen_ms=now_ms;if(candidate.dtim_period)candidate.timing_ms=now_ms;unsigned slot=count;
        for(unsigned i=0;i<count;++i){bool same=true;for(unsigned j=0;j<6;++j)same&=entries[i].bssid[j]==candidate.bssid[j];if(same){slot=i;break;}}
        if(slot==count){
            if(count<maximum)++count;
            else{
                // A later channel full of hidden APs must not evict the
                // visible networks collected on earlier passes.
                auto priority=[](const Bss& b){
                    if(b.hidden||!b.ssid_length)return 0;
                    if(b.security!=Security::wpa2_ccmp)return 1;
                    return b.dtim_period&&b.rate_count&&!b.unsupported_basic_rate?3:2;
                };
                auto weaker=[&](const Bss& a,const Bss& b){
                    if(priority(a)!=priority(b))return priority(a)<priority(b);
                    if(a.signal_dbm!=b.signal_dbm)return a.signal_dbm<b.signal_dbm;
                    return a.seen_ms<b.seen_ms;
                };
                slot=0;
                for(unsigned i=1;i<count;++i)if(weaker(entries[i],entries[slot]))slot=i;
                if(weaker(candidate,entries[slot]))return true;
            }
        }else if(candidate.hidden&&!entries[slot].hidden){
            candidate.ssid_length=entries[slot].ssid_length;candidate.hidden=false;
            for(unsigned i=0;i<32;++i)candidate.ssid[i]=entries[slot].ssid[i];
        }
        // A probe response can follow a beacon without repeating the TIM.
        // Carry only timing from the same AP and unchanged security profile.
        if((frame[0]&0xfc)==0x50&&!candidate.dtim_period){
            const auto& prior=entries[slot];
            bool match=prior.dtim_period&&prior.channel==channel&&prior.beacon_interval==candidate.beacon_interval&&
                       prior.ssid_length==candidate.ssid_length&&prior.security==candidate.security&&
                       prior.rsn_bytes==candidate.rsn_bytes&&now_ms>=prior.timing_ms&&now_ms-prior.timing_ms<=1000;
            for(unsigned j=0;match&&j<6;++j)match=prior.bssid[j]==candidate.bssid[j];
            for(unsigned j=0;match&&j<prior.ssid_length;++j)match=prior.ssid[j]==candidate.ssid[j];
            for(unsigned j=0;match&&j<prior.rsn_bytes;++j)match=prior.rsn_ie[j]==candidate.rsn_ie[j];
            if(match){
                candidate.timing_ms=prior.timing_ms;candidate.dtim_period=prior.dtim_period;candidate.dtim_count=prior.dtim_count;
            }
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
