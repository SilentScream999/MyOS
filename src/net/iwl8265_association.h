#ifndef WYZAR_IWL8265_ASSOCIATION_H
#define WYZAR_IWL8265_ASSOCIATION_H
#include "iwl8265_scan.h"
// Bounded managed-station transport, adapted from public BSD/ISC iwm references.
// Optional owner callbacks handle EAPOL/encrypted data; keys stay in userspace.
namespace net::iwl8265::fw::association {
enum Phase:unsigned {not_requested,waiting_selection,configuring,authenticating,associating,complete,failed,handshaking,networking};
enum TxKind:unsigned {none_tx,auth_tx,assoc_tx,deauth_tx,eapol_tx,data_tx};
inline const char* tx_name(TxKind kind){
    switch(kind){
    case auth_tx:return "authentication";
    case assoc_tx:return "association";
    case deauth_tx:return "disconnect";
    case eapol_tx:return "EAPOL";
    case data_tx:return "encrypted data";
    default:return "unknown";
    }
}
// Only counters, signal levels and local timestamps survive a failed join.
struct JoinTrace {
    uint64_t associated=0,m1=0,m2=0,disconnect=0;
    unsigned m1_count=0,m2_count=0,m3_count=0,rejected=0,other_source=0,m2_status=0;
    int scan_signal=0,other_band=0,m1_signal=0,disconnect_signal=0;
    bool lost_after_m2()const{
        return associated&&m1_count&&m2_count&&!m3_count&&disconnect;
    }
};
struct LinkTrace {
    int signal=0;
    unsigned beacon_age_ms=0,tx_losses=0;
    bool active=false;
    void capture(int dbm,uint64_t last,uint64_t now,unsigned losses){
        active=true;signal=dbm;tx_losses=losses;
        beacon_age_ms=last&&now>=last?(unsigned)((now-last)/1000):UINT32_MAX;
    }
};
struct Summary {
    unsigned phase=not_requested,candidates=0,channel=0,last_command=0,auth_status=0,assoc_status=0,aid=0,tx_status=0,tx_packets=0;
    TxKind tx_kind=none_tx;
    bool auth_antenna_retry=false,auth_reply_retry=false;
    unsigned data_losses=0,last_loss_status=0,late_completions=0,disconnect_reason=0;
    unsigned event_reply_bytes=0,event_reply_flags=0,event_reply_status=0,event_reply_type=0,event_reply_mac=0,event_reply_error=0;
    bool mac_ready=false,binding_ready=false,event_ready=false,authenticated=false,associated=false;
    bool associated_mac=false,quota_ready=false,event_released=false;
    JoinTrace join{};
    LinkTrace link{};
    bool retry_auth_disconnect(const BootResult& result) const {
        return result.dma_disabled && result.error==peer_disassociated &&
               result.last_stage==association_auth && tx_kind==auth_tx &&
               !associated && disconnect_reason==8;
    }
    bool retry_auth_timeout(const BootResult& result) const {
        // A completed request with no matching AP reply. A missing TX
        // completion or an explicit rejection is a different failure.
        unsigned status=tx_status&255;
        return result.dma_disabled&&result.error==association_timeout&&
               result.last_stage==association_auth&&tx_kind==auth_tx&&tx_packets&&
               (status==1||status==2)&&!authenticated&&!associated&&!auth_status;
    }
};
// Pin the failure that triggered recovery while later retries update latest.
// No frame data, addresses, SSIDs or credentials are retained.
struct ConnectionFailure {
    unsigned count,error,stage,command,rx,tx;
    TxKind kind;
    unsigned status,reason,channel,attempt;
    JoinTrace join;
    LinkTrace link;
};
struct FailureHistory {
    ConnectionFailure first{},latest{};
    void begin(bool retry){if(!retry)first={};}
    void record(const BootResult& result,const Summary& s,unsigned attempt,unsigned rx,unsigned tx){
        latest={latest.count+1,result.error,result.last_stage,s.last_command,rx,tx,s.tx_kind,
                s.tx_status,s.disconnect_reason,s.channel,attempt,s.join,s.link};
        if(!first.count)first=latest;
    }
    bool multiple()const{return first.count&&first.count!=latest.count;}
};
template<class Pci,class Io> struct Trial {
    using Runtime=runtime::Checkpoint<Pci,Io>;using Transport=typename Runtime::Transport;
    scan::Collector<Pci,Io> scanner;Summary summary{};
    Runtime* runtime=nullptr;Transport* transport=nullptr;net::wifi::Bss target{};
    uint8_t scratch[192]{},frame[1600]{},mac_context[148]{};unsigned frame_bytes=0,tx_index=0,waiting_tx_index=0,rate=0;
    uint64_t beacon_tsf=0,beacon_received_at=0;unsigned beacon_system_time=0;bool fresh_beacon=false,closing=false;
    bool tx_done=false,tx_pending=false,event_known=false,event_seen=false,time_ready=false;unsigned event_id=0,seen_event_id=0,seen_event_status=0;
    void* context=nullptr;
    void (*progress)(void*,Trial&,Runtime&,Transport&)=nullptr;
    int (*selection)(void*)=nullptr; // -2 wait, -1 cancel/dead owner, otherwise frozen table index.
    bool (*cancelled)(void*)=nullptr;
    void (*pause)(void*)=nullptr;
    bool (*after_association)(void*,Trial&)=nullptr;
    int (*eapol_received)(void*,const uint8_t*,unsigned)=nullptr;
    int (*air_received)(void*,const uint8_t*,unsigned)=nullptr;
    explicit Trial(net::wifi::ScanTable& table):scanner(table){}
    ~Trial(){for(unsigned i=0;i<sizeof(target);++i)((volatile uint8_t*)&target)[i]=0;clear();for(unsigned i=0;i<sizeof(frame);++i)((volatile uint8_t*)frame)[i]=0;for(unsigned i=0;i<sizeof(mac_context);++i)((volatile uint8_t*)mac_context)[i]=0;}
    void clear(){for(unsigned i=0;i<sizeof(scratch);++i)scratch[i]=0;}
    void publish(){if(progress)progress(context,*this,*runtime,*transport);}
    bool error(unsigned code){summary.phase=failed;bool result=transport->error(code);publish();return result;}
    bool gate(){
        if(!closing&&cancelled&&cancelled(context))return error(association_cancelled);
        if(scanner.mcc_valid){unsigned country=scanner.mcc_hint,source=scanner.mcc_source;scanner.mcc_valid=false;
            if(!runtime->regulatory(*transport,country,source))return false;}
        if(runtime->country_mismatch())return error(country_mismatch);
        unsigned channel=target.channel;if(!runtime->client_allowed(channel)||!target.initial_join_allowed||
           target.security!=net::wifi::Security::wpa2_ccmp||target.hidden||!target.ssid_length||target.ssid_length>32||!target.rate_count||target.rate_count>12||
           target.beacon_interval<16||!target.dtim_period||target.unsupported_basic_rate)return error(association_target);
        bool self=true;for(unsigned i=0;i<6;++i)self&=target.bssid[i]==runtime->address[i];if(self)return error(association_target);
        uint32_t value;if(!transport->read(gp,value))return false;
        return value&radio_enabled?true:error(radio_blocked);
    }
    bool send(unsigned code,unsigned length){
        bool valid=(code==0xd1&&length==92)||(code==0x28&&length==148)||(code==8&&length==36)||
            (code==0x2b&&length==24)||(code==0x1d&&length==12)||(code==0x18&&length==48)||(code==0x29&&length==36)||(code==0x2c&&length==64);
        if(!valid)return error(command_rejected);summary.last_command=runtime->summary.last_command=code;publish();return transport->send_command(code,0,scratch,length);
    }
    bool configure(){
        transport->result.stage=association_setup;summary.phase=configuring;publish();
        if(!gate())return false;
        // Smart FIFO INIT_OFF, using the upstream unassociated defaults.
        clear();nvm::store32(scratch,3);nvm::store32(scratch+4,4096);nvm::store32(scratch+8,8192);
        for(unsigned i=0;i<10;++i){nvm::store32(scratch+12+i*4,1000000);nvm::store32(scratch+52+i*4,(i&1)?400:160);}
        if(!send(0xd1,92))return false;
        const uint8_t values[12]={2,4,11,22,12,18,24,36,48,72,96,108},plcp[12]={10,20,55,110,13,15,5,7,9,11,1,3};
        unsigned cck=0,ofdm=0,lowest_cck=4,lowest_ofdm=12,chosen=255,chosen_rate=255;
        for(unsigned i=0;i<target.rate_count;++i)for(unsigned j=target.channel>14?4:0;j<12;++j)if((target.rates[i]&127)==values[j]){
            if((target.rates[i]&128)&&values[j]<chosen_rate){chosen=j;chosen_rate=values[j];}
            if(target.rates[i]&128){if(j<4){cck|=1u<<j;if(j<lowest_cck)lowest_cck=j;}else{ofdm|=1u<<(j-4);if(j<lowest_ofdm)lowest_ofdm=j;}}
        }
        if(chosen==255)return error(association_target);
        if(lowest_ofdm>8)ofdm|=1u<<4;if(lowest_ofdm>6)ofdm|=1u<<2;ofdm|=1;
        if(target.channel<=14)for(unsigned i=0;i<4;++i)if(i<lowest_cck)cck|=1u<<i;
        unsigned antenna=runtime->nvm.tx_antennas&(~runtime->nvm.tx_antennas+1);
        rate=plcp[chosen]|(chosen<4?1u<<9:0)|(antenna<<14);
        clear();nvm::store32(scratch+4,1);nvm::store32(scratch+8,5);
        for(unsigned i=0;i<6;++i){scratch[16+i]=runtime->address[i];scratch[24+i]=target.bssid[i];}
        nvm::store32(scratch+32,cck);nvm::store32(scratch+36,ofdm);
        nvm::store32(scratch+44,target.capabilities&32?32:0);nvm::store32(scratch+48,target.capabilities&1024?16:0);
        // The bounded handshake listens for plaintext EAPOL before the MAC is
        // promoted to a persistent associated context. Kernel RX still pins the
        // peer, destination, channel, frame class and EAPOL-Key formats.
        nvm::store32(scratch+52,2|4|8|16|64|(after_association?1:0));
        for(unsigned i=0;i<4;++i){unsigned at=60+i*8;nvm::store16(scratch+at,15);nvm::store16(scratch+at+2,1023);scratch[at+4]=2;scratch[at+5]=1u<<i;}
        unsigned bi=target.beacon_interval,dtim=bi*target.dtim_period;
        nvm::store32(scratch+116,bi);nvm::store32(scratch+120,(uint32_t)((1ull<<32)/bi));
        nvm::store32(scratch+124,dtim);nvm::store32(scratch+128,(uint32_t)((1ull<<32)/dtim));nvm::store32(scratch+132,10);
        for(unsigned i=0;i<148;++i)mac_context[i]=scratch[i];
        if(!send(0x28,148))return false;summary.mac_ready=true;
        clear();nvm::store32(scratch+4,2);scratch[16]=target.channel<=14?1:0;scratch[17]=target.channel;nvm::store32(scratch+20,runtime->nvm.tx_antennas);
        unsigned chains=runtime->nvm.rx_antennas==3?2:1;nvm::store32(scratch+24,(runtime->nvm.rx_antennas<<1)|(chains<<10)|(chains<<12));
        if(!send(8,36))return false;
        clear();nvm::store32(scratch+4,1);nvm::store32(scratch+12,0xffffffff);nvm::store32(scratch+16,0xffffffff);
        if(!send(0x2b,24))return false;
        if(transport->response_length<4||le32(runtime->memory+nvm::reply_buffer))return error(command_rejected);summary.binding_ready=true;
        if(!transport->lock_mac())return false;transport->io.write(0x460,0);
        clear();scratch[4]=1;scratch[7]=64;if(!send(0x1d,12))return false;
        clear();nvm::store16(scratch+2,0xffff);for(unsigned i=0;i<6;++i)scratch[8+i]=target.bssid[i];nvm::store32(scratch+40,1);
        if(!send(0x18,48))return false;
        if(transport->response_length<4||(le32(runtime->memory+nvm::reply_buffer)&255)!=1)return error(command_rejected);
        clear();nvm::store32(scratch+4,1);nvm::store32(scratch+16,500);nvm::store32(scratch+24,1);nvm::store32(scratch+28,5000);scratch[32]=1;nvm::store16(scratch+34,0x803);
        bool sent=send(0x29,36);
        summary.event_reply_bytes=transport->response_length;summary.event_reply_flags=transport->response_flags;
        const uint8_t* reply=runtime->memory+nvm::reply_buffer;
        if(summary.event_reply_bytes>=4)summary.event_reply_status=le32(reply);
        if(summary.event_reply_bytes>=8)summary.event_reply_type=le32(reply+4);
        if(summary.event_reply_bytes>=16)summary.event_reply_mac=le32(reply+12);
        // Retain only protocol status/type/context, never reply payload bytes or
        // any network identity. Distinguish a transport rejection from our
        // stricter time-event response checks before asking for another run.
        if(!sent){summary.event_reply_error=1;publish();return false;}
        if(summary.event_reply_bytes!=16)summary.event_reply_error=2;
        // Upstream iwm takes the UID/type from this acknowledgement without
        // using its status as proof that the event was scheduled. Accept the
        // zero-status acknowledgement too, but still reject explicit error bits
        // and require a successful, matching start notification before any TX.
        else if(summary.event_reply_status&~1u)summary.event_reply_error=3;
        else if(summary.event_reply_type)summary.event_reply_error=4;
        else if(summary.event_reply_mac)summary.event_reply_error=5;
        if(summary.event_reply_error)return error(command_rejected);
        event_id=le32(runtime->memory+nvm::reply_buffer+8);event_known=true;
        if(event_seen&&event_id==seen_event_id&&!seen_event_status){summary.event_reply_error=6;return error(command_rejected);}
        time_ready=event_seen&&event_id==seen_event_id&&seen_event_status;
        if(!transport->receive(0,0,0,&time_ready,500000,association_timeout))return false;
        summary.event_ready=true;publish();return true;
    }
    void management(unsigned subtype){
        for(unsigned i=0;i<sizeof(frame);++i)frame[i]=0;frame[0]=subtype;
        for(unsigned i=0;i<6;++i){frame[4+i]=target.bssid[i];frame[10+i]=runtime->address[i];frame[16+i]=target.bssid[i];}frame_bytes=24;
    }
    bool promote_mac(){
        transport->result.stage=wireless_data_setup;
        if(runtime->metadata.quota_version!=2)return error(runtime_metadata);if(!gate())return false;
        if(fresh_beacon&&runtime->io.now_us()-beacon_received_at>500000)fresh_beacon=false;
        if(!transport->receive(0,0,0,&fresh_beacon,500000,association_timeout))return false;
        clear();for(unsigned i=0;i<148;++i)scratch[i]=mac_context[i];nvm::store32(scratch+4,2);
        nvm::store32(scratch+52,94);nvm::store32(scratch+100,1);
        uint64_t offset=(uint64_t)target.dtim_count*target.beacon_interval*1024;
        if(beacon_tsf>UINT64_MAX-offset)return error(bad_notification);uint64_t tsf=beacon_tsf+offset;
        nvm::store32(scratch+104,beacon_system_time+(uint32_t)offset);nvm::store32(scratch+108,(uint32_t)tsf);nvm::store32(scratch+112,tsf>>32);
        unsigned bi=target.beacon_interval,dtim=bi*target.dtim_period;
        nvm::store32(scratch+116,bi);nvm::store32(scratch+120,(uint32_t)((1ull<<32)/bi));nvm::store32(scratch+124,dtim);nvm::store32(scratch+128,(uint32_t)((1ull<<32)/dtim));
        nvm::store32(scratch+136,summary.aid);nvm::store32(scratch+140,beacon_system_time);
        if(!send(0x28,148))return false;summary.associated_mac=true;
        clear();for(unsigned i=0;i<4;++i)nvm::store32(scratch+i*16,0xffffffff);nvm::store32(scratch,0);nvm::store32(scratch+4,128);
        if(!send(0x2c,64))return false;summary.quota_ready=true;
        // The associated MAC and binding quota now schedule reception, so end
        // the temporary protection before allowing the longer encrypted check.
        clear();nvm::store32(scratch+4,3);nvm::store32(scratch+8,event_id);
        if(!send(0x29,36))return false;summary.event_released=true;summary.phase=networking;publish();return true;
    }
    void segment(uint8_t* descriptor,unsigned index,uint64_t address,unsigned length){
        nvm::store32(descriptor+4+index*6,(uint32_t)address);nvm::store16(descriptor+8+index*6,((address>>32)&15)|(length<<4));
    }
    unsigned consecutive_losses=0,data_antenna=0;
    bool transmit(bool live_data=false){
        if(!gate())return false;
        if(target.channel>14&&frame[0]==0xb0&&
           (!fresh_beacon||runtime->io.now_us()-beacon_received_at>600000))
            return error(association_timeout);
        if(!transport->lock_mac())return false;
        if(frame_bytes<26||frame_bytes>sizeof(frame))return error(command_rejected);
        summary.tx_kind=frame[0]==0xb0?auth_tx:frame[0]==0?assoc_tx:frame[0]==0xc0?deauth_tx:
                        frame[0]==8?(frame[1]&0x40?data_tx:eapol_tx):none_tx;
        transport->clear(0,2048);uint8_t* bytes=runtime->memory;bytes[0]=0x1c;bytes[2]=tx_index;
        uint8_t* tx=bytes+4;nvm::store16(tx,frame_bytes);nvm::store32(tx+4,8|4096|8192);
        unsigned tx_rate=rate;
        if(live_data&&summary.tx_kind==data_tx&&data_antenna)
            tx_rate=(rate&~(15u<<14))|(data_antenna<<14);
        nvm::store32(tx+12,tx_rate);
        nvm::store32(tx+40,0xffffffff);nvm::store32(tx+44,(uint32_t)(runtime->physical+12));tx[48]=(runtime->physical+12)>>32;tx[49]=60;tx[50]=15;
        nvm::store16(tx+52,(frame[0]==0||frame[0]==8)?3:2);
        for(unsigned i=0;i<24;++i)bytes[60+i]=frame[i];for(unsigned i=24;i<frame_bytes;++i)bytes[128+i-24]=frame[i];
        uint8_t* descriptor=runtime->memory+tx_descriptors+tx_index*128;for(unsigned i=0;i<128;++i)descriptor[i]=0;descriptor[3]=3;
        segment(descriptor,0,runtime->physical,16);segment(descriptor,1,runtime->physical+16,68);segment(descriptor,2,runtime->physical+128,frame_bytes-24);
        waiting_tx_index=tx_index;tx_done=false;tx_pending=true;summary.tx_status=0;summary.last_command=0x1c;if(!live_data)publish();
        transport->io.publish();tx_index=(tx_index+1)&255;transport->io.write(0x460,tx_index);
        if(live_data&&summary.tx_kind==data_tx){
            // Keep the original descriptor pending. Never replay a protected frame.
            if(!transport->receive(0,0,0,&tx_done,1000000,boot_ok))return false;
            if(!tx_done){
                if(!transport->receive(0,0,0,&tx_done,1000000,live_tx_timeout))return false;
                ++summary.late_completions;
            }
        }else if(!transport->receive(0,0,0,&tx_done,1000000,association_timeout))return false;
        unsigned status=summary.tx_status&255;
        // A completed open-system auth request exhausted its ACK retries.
        // Try the other enabled antenna once within the same protection
        // window. Recheck cancellation, regulatory state and beacon age.
        if(!live_data&&summary.tx_kind==auth_tx&&!summary.authenticated&&
           !summary.auth_antenna_retry&&!summary.auth_reply_retry&&(status==0x82||status==0x83)){
            unsigned other=runtime->nvm.tx_antennas&~(rate>>14);
            if(other){
                summary.auth_antenna_retry=true;
                rate=(rate&~(15u<<14))|((other&(~other+1))<<14);
                return transmit(false);
            }
        }
        // Intel TX_STATUS_FAIL_SHORT_LIMIT / LONG_LIMIT. Only completed
        // protected data may be lost. Never replay a CCMP packet number.
        if(live_data&&summary.tx_kind==data_tx&&(status==0x82||status==0x83)){
            ++summary.data_losses;summary.last_loss_status=summary.tx_status;
            unsigned remaining=runtime->nvm.tx_antennas&~(tx_rate>>14);
            if(remaining)data_antenna=remaining&(~remaining+1);
            // Allow all four DHCP discovery attempts before link recovery.
            if(++consecutive_losses<4){publish();return true;}
        }
        if(status!=1&&status!=2)return error(association_transmit);
        consecutive_losses=0;
        if(frame[0]!=8)++summary.tx_packets;return true;
    }
    int packet(unsigned code,unsigned group,unsigned queue,unsigned index,const uint8_t* p,unsigned length){
        if(code==0x1c&&!group&&queue==0&&index==waiting_tx_index&&tx_pending){
            if(length!=44||p[0]!=1){error(bad_notification);return -1;}summary.tx_status=le16(p+36);tx_done=true;tx_pending=false;
            if(summary.tx_kind==eapol_tx&&frame_bytes>=39&&frame[37]==1&&frame[38]==10){
                auto& j=summary.join;j.m2_status=summary.tx_status;
                unsigned status=summary.tx_status&255;
                if(status==1||status==2){++j.m2_count;j.m2=runtime->io.now_us();}
            }
            return 1;
        }
        if(code==0x2a&&!group){
            if(length!=24){error(bad_notification);return -1;}
            if(!le32(p+12)&&(le32(p+16)&1)){
                seen_event_id=le32(p+8);event_seen=true;seen_event_status=le32(p+20);
                if(event_known&&seen_event_id==event_id&&!seen_event_status){summary.event_reply_error=6;error(command_rejected);return -1;}
                time_ready=event_known&&seen_event_id==event_id&&seen_event_status;
            }return 1;
        }
        if(code==0xc1&&!group){
            scanner.notification(code,group,p,length);
            if(length<8)return 1;unsigned size=le16(p);if(size<26||size>length-8||(le16(p+2)&0x2000)||(le32(p+4+size)&3)!=3||!scanner.phy_valid||scanner.phy_channel!=target.channel)return 1;
            const uint8_t* f=p+4;
            if((air_received||target.channel>14)&&f[0]==0x80){net::wifi::Bss beacon;
                if(net::wifi::parse_beacon(f,size,target.channel,scanner.phy_signal,beacon)&&beacon.beacon_interval>=16&&beacon.dtim_period&&beacon.rsn_bytes==target.rsn_bytes){
                    bool same=beacon.ssid_length==target.ssid_length;
                    for(unsigned i=0;i<target.ssid_length;++i)same&=beacon.ssid[i]==target.ssid[i];
                    for(unsigned i=0;i<6;++i)same&=beacon.bssid[i]==target.bssid[i];
                    for(unsigned i=0;i<target.rsn_bytes;++i)same&=beacon.rsn_ie[i]==target.rsn_ie[i];
                    if(same){beacon_tsf=le32(f+24)|((uint64_t)le32(f+28)<<32);beacon_system_time=scanner.phy_system_time;beacon_received_at=runtime->io.now_us();
                        target.signal_dbm=beacon.signal_dbm;target.beacon_interval=beacon.beacon_interval;target.dtim_period=beacon.dtim_period;target.dtim_count=beacon.dtim_count;fresh_beacon=true;}}
                return 1;
            }
            if(air_received&&summary.phase==networking&&(f[0]==8||f[0]==0x88)&&(f[1]&0x40)){
                if(air_received(context,f,size)<0){error(bad_notification);return -1;}return 1;
            }
            if(eapol_received&&(summary.phase==associating||summary.phase==handshaking||summary.phase==networking)&&(f[0]==8||f[0]==0x88)){
                bool qos=f[0]==0x88;unsigned header=qos?26:24;
                if((f[1]&0xc7)!=2||(le16(f+22)&15)||(qos&&(f[24]&0x80))||size<header+8)return 1;
                for(unsigned i=0;i<6;++i)if(f[4+i]!=runtime->address[i]||f[10+i]!=target.bssid[i])return 1;
                const uint8_t snap[8]={0xaa,0xaa,3,0,0,0,0x88,0x8e};for(unsigned i=0;i<8;++i)if(f[header+i]!=snap[i])return 1;
                for(unsigned i=0;i<6;++i)if(f[16+i]!=target.bssid[i]){
                    if(summary.phase!=networking)++summary.join.other_source;
                    return 1;
                }
                const auto* key=f+header+8;unsigned bytes=size-header-8;
                int accepted=eapol_received(context,key,bytes);
                if(accepted<0){error(bad_notification);return -1;}
                if(summary.phase!=networking){
                    auto& j=summary.join;
                    if(!accepted||bytes<7)++j.rejected;
                    else if(key[5]==0&&key[6]==0x8a){
                        ++j.m1_count;j.m1=runtime->io.now_us();j.m1_signal=scanner.phy_signal;
                    }else if(key[5]==0x13&&key[6]==0xca)++j.m3_count;
                }
                return 1;
            }
            if(le16(f)&0xc703||(le16(f+22)&15))return 1;
            for(unsigned i=0;i<6;++i)if(f[4+i]!=runtime->address[i]||f[10+i]!=target.bssid[i]||f[16+i]!=target.bssid[i])return 1;
            if(f[0]==0xb0&&summary.phase==authenticating&&size>=30&&le16(f+24)==0&&le16(f+26)==2){summary.auth_status=le16(f+28);
                if(summary.auth_status){error(summary.auth_status==37?auth_declined:association_rejected);return -1;}summary.authenticated=true;}
            else if(f[0]==0x10&&summary.phase==associating&&size>=30){summary.assoc_status=le16(f+26);summary.aid=le16(f+28)&0x3fff;
                if(summary.assoc_status||(le16(f+28)&0xc000)!=0xc000||!summary.aid||summary.aid>2007){error(association_rejected);return -1;}summary.associated=true;summary.join.associated=runtime->io.now_us();}
            else if(f[0]==0xc0||f[0]==0xa0){
                summary.disconnect_reason=le16(f+24);
                if(summary.phase==handshaking||summary.phase==associating){
                    summary.join.disconnect=runtime->io.now_us();
                    summary.join.disconnect_signal=scanner.phy_signal;
                }
                error(f[0]==0xc0?peer_deauthenticated:peer_disassociated);return -1;
            }
            return 1;
        }return 0;
    }
    static int on_packet(void* p,unsigned code,unsigned group,unsigned queue,unsigned index,const uint8_t* bytes,unsigned length){return ((Trial*)p)->packet(code,group,queue,index,bytes,length);}
    bool run(Runtime& owner,Transport& control){
        runtime=&owner;transport=&control;const unsigned versions[7]={1,5,1,3,2,1,3};
        for(unsigned i=0;i<7;++i)if(owner.metadata.association_versions[i]!=versions[i])return error(runtime_metadata);
        scanner.requested_passes=3;if(!scanner.run(owner,control))return false;scanner.freeze_table=true;
        for(unsigned i=0;i<scanner.table.count;++i)summary.candidates+=scanner.table.entries[i].initial_join_allowed;
        if(!summary.candidates)return error(owner.country_mismatch()?country_mismatch:association_target);
        summary.phase=waiting_selection;transport->began=owner.io.now_us();transport->deadline_us=60000000;publish();
        bool selected=false;
        while(owner.io.now_us()-transport->began<60000000){
            int index=selection?selection(context):-1;if(index==-1)return error(association_cancelled);
            if(index>=0){if((unsigned)index>=scanner.table.count||!scanner.table.entries[index].initial_join_allowed)return error(association_target);target=scanner.table.entries[index];selected=true;break;}
            if(!transport->poll_notifications())return false;if(pause)pause(context);else owner.io.delay_us(5000);
        }
        if(!selected)return error(association_timeout);summary.channel=target.channel;transport->began=owner.io.now_us();
        summary.join.scan_signal=target.signal_dbm;
        for(unsigned i=0;i<scanner.table.count;++i){
            const auto& b=scanner.table.entries[i];
            if(!b.initial_join_allowed||b.hidden||b.security!=target.security||
               b.ssid_length!=target.ssid_length||(b.channel>14)==(target.channel>14)||
               b.signal_dbm>=0||b.signal_dbm<=-127)continue;
            unsigned k=0;while(k<b.ssid_length&&b.ssid[k]==target.ssid[k])++k;
            if(k==b.ssid_length&&(!summary.join.other_band||b.signal_dbm>summary.join.other_band))
                summary.join.other_band=b.signal_dbm;
        }
        // The optional userspace handshake must finish inside the 5000-TU
        // protection event. Start the stricter five-second budget before setup.
        transport->deadline_us=after_association?5000000:10000000;
        transport->packet_context=this;transport->packet_handler=on_packet;
        if(!configure())return false;
        if(target.channel>14){
            // A scan entry can be up to a minute old. Require a matching
            // beacon after target selection even for a passive-only channel.
            if(fresh_beacon&&runtime->io.now_us()-beacon_received_at>500000)fresh_beacon=false;
            if(!transport->receive(0,0,0,&fresh_beacon,600000,association_timeout))return false;
        }
        summary.phase=authenticating;transport->result.stage=association_auth;publish();management(0xb0);nvm::store16(frame+26,1);frame_bytes=30;
        if(!transmit())return false;
        // Share one extra open-system request between TX-loss recovery and
        // missing replies. Keep the original response deadline. Never retry
        // an AP rejection, an uncompleted descriptor, or an EAPOL frame here.
        const uint64_t auth_start=runtime->io.now_us();
        if(!transport->receive(0,0,0,&summary.authenticated,400000,boot_ok))return false;
        if(!summary.authenticated){
            if(!summary.auth_antenna_retry&&runtime->io.now_us()-auth_start<2000000&&
               (target.channel<=14||(fresh_beacon&&runtime->io.now_us()-beacon_received_at<=600000))){
                summary.auth_reply_retry=true;
                if(!transmit())return false;
            }
            if(!summary.authenticated){
                uint64_t elapsed=runtime->io.now_us()-auth_start;
                if(elapsed>=2000000)return error(association_timeout);
                if(!transport->receive(0,0,0,&summary.authenticated,2000000-elapsed,association_timeout))return false;
            }
        }
        summary.phase=associating;transport->result.stage=association_wait;publish();management(0);
        nvm::store16(frame+24,(target.capabilities&(32|1024))|1|16);nvm::store16(frame+26,10);frame_bytes=28;
        frame[frame_bytes++]=0;frame[frame_bytes++]=target.ssid_length;for(unsigned i=0;i<target.ssid_length;++i)frame[frame_bytes++]=target.ssid[i];
        unsigned first=target.rate_count>8?8:target.rate_count;frame[frame_bytes++]=1;frame[frame_bytes++]=first;
        for(unsigned i=0;i<first;++i)frame[frame_bytes++]=target.rates[i];
        if(target.rate_count>first){frame[frame_bytes++]=50;frame[frame_bytes++]=target.rate_count-first;for(unsigned i=first;i<target.rate_count;++i)frame[frame_bytes++]=target.rates[i];}
        const uint8_t rsn[22]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};for(unsigned i=0;i<22;++i)frame[frame_bytes++]=rsn[i];
        if(!transmit()||!transport->receive(0,0,0,&summary.associated,2000000,association_timeout))return false;
        if(after_association){summary.phase=handshaking;publish();if(!after_association(context,*this))return false;}
        // End the trial cleanly; WPA2 authentication/link activation is separate.
        closing=true;management(0xc0);nvm::store16(frame+24,3);frame_bytes=26;if(!transmit())return false;
        summary.phase=complete;publish();return true;
    }
    static bool continue_trial(void* p,Runtime& owner,Transport& control){return ((Trial*)p)->run(owner,control);}
};
}
#endif
