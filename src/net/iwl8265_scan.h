#ifndef WYZAR_IWL8265_SCAN_H
#define WYZAR_IWL8265_SCAN_H
#include "iwl8265_runtime.h"
#include "wifi_scan.h"
// Passive UMAC scanning, adapted from FreeBSD 14.2 iwm (BSD/ISC notices in
// third_party/iwl8265/DRIVER-NOTICES.txt). No data TX or join command is exposed.
namespace net::iwl8265::fw::scan {
namespace rt=net::iwl8265::fw::runtime;
namespace nv=net::iwl8265::fw::nvm;
struct Summary {
    bool configured=false,started=false,complete=false,auxiliary=false,finished=false;
    unsigned channels=0,frames=0,beacons=0,crc_dropped=0,malformed=0,networks=0,supported=0,unsupported_padding=0;
    unsigned last_command=0,status=0,mcc_updates=0;
    unsigned station_version=0,station_bytes=0,station_status=0;
    unsigned seen5=0,eligible5=0,eligible24=0;
    unsigned hidden5=0,security5=0,timing5=0,rates5=0;
    unsigned allowed5=0,dfs5=0,uniform5=0,map5=0;
    unsigned seen24=0,allowed24=0,metadata24=0,uniform24=0;
    unsigned indoor_only=0,indoor_ca_hint=0;
    uint16_t domains[4]{}; // Initial firmware domain, then one per completed pass.
    unsigned domain_matches=0;
    unsigned first_channels=0,second_channels=0,first_ms=0,total_ms=0;
    unsigned passes=0,last_hint_country=0,last_hint_source=0,country_match=0,country_other=0,country_absent=0;
};
// Keep aggregate evidence across retries without retaining any AP identifiers.
struct CountryMismatch {
    unsigned count=0,attempt=0,matches=0,source=0;
    uint16_t domains[4]{},final_domain=0;
    void observe(unsigned epoch,const Summary& scan,const rt::Summary& runtime){
        if(!scan.finished||scan.passes!=3||!runtime.firmware_country||
           runtime.firmware_country==0x3030||runtime.firmware_country==0x4341)return;
        ++count;attempt=epoch;matches=scan.domain_matches;source=runtime.firmware_source;
        for(unsigned i=0;i<4;++i)domains[i]=scan.domains[i];
        final_domain=runtime.firmware_country;
    }
};
template<class Pci,class Io> struct Collector {
    using Runtime=rt::Checkpoint<Pci,Io>;using Transport=typename Runtime::Transport;
    net::wifi::ScanTable& table;Summary summary{};
    Runtime* runtime=nullptr;Transport* transport=nullptr;
    uint8_t scratch[1800]{};unsigned selected[rt::survey_count]{},channel_count=0;
    unsigned phy_channel=0,phy_system_time=0;int phy_signal=-127;bool phy_valid=false;
    uint16_t mcc_hint=0;unsigned mcc_source=0;bool mcc_valid=false;
    unsigned requested_passes=1;
    unsigned priority[12]{},priority_count=0;
    bool focused=false;
    void prioritize(unsigned channel){
        if(!channel||priority_count==12)return;
        for(unsigned i=0;i<priority_count;++i)if(priority[i]==channel)return;
        priority[priority_count++]=channel;
    }
    void (*first_pass)()=nullptr;
    bool (*wanted)(const net::wifi::Bss&)=nullptr;
    static bool eligible(const net::wifi::Bss& b){
        return !b.hidden&&b.ssid_length&&b.security==net::wifi::Security::wpa2_ccmp&&
               b.rsn_bytes&&b.beacon_interval>=16&&b.dtim_period&&b.rate_count&&!b.unsupported_basic_rate;
    }
    unsigned active_uid=0;
    bool freeze_table=false;
    explicit Collector(net::wifi::ScanTable& results):table(results){}
    ~Collector(){for(unsigned i=0;i<sizeof(scratch);++i)((volatile uint8_t*)scratch)[i]=0;}
    void clear(){for(unsigned i=0;i<sizeof(scratch);++i)scratch[i]=0;}
    bool allowed_channel(unsigned channel)const{
        for(unsigned i=0;i<channel_count;++i)if(selected[i]==channel)return true;return false;
    }
    bool send(unsigned opcode,unsigned group,unsigned length){
        bool allowed=(!group&&((opcode==0x1d&&length==12)||(opcode==0x18&&length==summary.station_bytes)||
            (opcode==8&&length==36)||(opcode==0x77&&length==4)))||
            (group==1&&((opcode==0x0c&&length==36+runtime->metadata.scan_channels)||
                (opcode==0x0d&&length==48+runtime->metadata.scan_channels*8+1220)));
        if(!allowed||length>sizeof(scratch))return transport->error(scan_invalid);
        summary.last_command=runtime->summary.last_command=opcode;
        uint32_t control;if(!transport->read(gp,control))return false;
        if(!(control&radio_enabled))return transport->error(radio_blocked);
        return transport->send_command(opcode,group,scratch,length);
    }
    bool setup(){
        const auto& metadata=runtime->metadata;
        if(!metadata.has_capability(2)||!metadata.has_api(32)||metadata.scan_version!=7||
           metadata.scan_config_version!=2||metadata.scan_channels<rt::survey_count||metadata.scan_channels>64)return transport->error(scan_invalid);
        // STA_TYPE is independent of the RX API. This firmware advertises it
        // even on the 8265's legacy RX path, requiring the extended v10 body.
        summary.station_version=metadata.station_version;
        bool typed_station=metadata.has_api(30);
        if(metadata.station_version!=(typed_station?10u:7u))return transport->error(scan_invalid);
        summary.station_bytes=typed_station?48:44;
        for(unsigned i=0;i<51;++i){unsigned channel=rt::channels[i];
            bool band=channel<=14?runtime->nvm.band24:runtime->nvm.band5;
            if(band&&rt::host_channel(channel)&&(runtime->nvm_flags[i]&1)&&(runtime->regulatory_flags[i]&1)){
                if(channel_count==rt::survey_count)return transport->error(scan_invalid);selected[channel_count++]=channel;
            }
        }
        if(!channel_count)return transport->error(regulatory_invalid);summary.channels=channel_count;
        if(!transport->lock_mac())return false;
        // Initialize an empty auxiliary queue; no frame descriptor is submitted.
        transport->io.write(0x460,15u<<8);
        clear();scratch[1]=1;scratch[3]=15;scratch[4]=1;scratch[6]=5;scratch[7]=64;
        if(!send(0x1d,0,12))return false;
        clear();nv::store16(scratch+2,0xffff);nv::store32(scratch+4,4);scratch[16]=1;nv::store32(scratch+40,1u<<15);
        if(typed_station)scratch[35]=4; // AUX_ACTIVITY; remaining v10 fields stay zero.
        if(!send(0x18,0,summary.station_bytes))return false;
        if(transport->response_length<4)return transport->error(scan_failed);
        summary.station_status=le32(runtime->memory+nv::reply_buffer);
        if((summary.station_status&255)!=1)return transport->error(scan_failed);
        summary.auxiliary=true;
        for(unsigned id=0;id<3;++id){
            clear();nv::store32(scratch,id);nv::store32(scratch+4,1);
            scratch[16]=selected[0]<=14?1:0;scratch[17]=selected[0];
            nv::store32(scratch+20,runtime->nvm.tx_antennas);
            unsigned chains=runtime->nvm.rx_antennas==3?2:1;
            nv::store32(scratch+24,(runtime->nvm.rx_antennas<<1)|(chains<<10)|(chains<<12));
            if(!send(8,0,36))return false;
        }
        clear();if(!send(0x77,0,4))return false; // no device power saving in this bounded job.
        // Reorder only the intersection already accepted by hardware and host.
        unsigned first=0;
        for(unsigned i=0;i<priority_count;++i)for(unsigned j=first;j<channel_count;++j){
            if(selected[j]!=priority[i])continue;
            unsigned ch=selected[j];selected[j]=selected[first];selected[first++]=ch;break;
        }
        summary.first_channels=focused&&first?(first>8?8:first):channel_count;
        return configure();
    }
    bool configure(){
        // A refreshed regulatory map may only shrink this attempt's subset.
        unsigned kept=0;
        for(unsigned i=0;i<channel_count;++i)for(unsigned j=0;j<51;++j)
            if(selected[i]==rt::channels[j]&&(runtime->nvm_flags[j]&1)&&(runtime->regulatory_flags[j]&1))selected[kept++]=selected[i];
        channel_count=kept;summary.channels=kept;
        if(!kept)return transport->error(regulatory_invalid);
        clear();unsigned flags=1u|(0xefu<<8)|(1u<<17)|(channel_count<<26);
        // ALLOW_CHUB_REQS and PRE_SCAN_PASSIVE2ACTIVE deliberately stay clear.
        nv::store32(scratch,flags);nv::store32(scratch+4,runtime->nvm.tx_antennas);
        nv::store32(scratch+8,runtime->nvm.rx_antennas);nv::store32(scratch+12,0x0fff0fff);
        scratch[25]=110;scratch[26]=44;scratch[27]=90;
        for(unsigned i=0;i<6;++i)scratch[28+i]=runtime->address[i];scratch[34]=1;
        for(unsigned i=0;i<channel_count;++i)scratch[36+i]=selected[i];
        if(!send(0x0c,1,36+runtime->metadata.scan_channels))return false;
        summary.configured=true;return true;
    }
    bool start(){
        clear();unsigned channels=runtime->metadata.scan_channels,tail=48+channels*8;
        active_uid=summary.passes<<8;nv::store32(scratch+4,active_uid);
        // One undirected passive iteration; zero per-channel SSID masks.
        nv::store32(scratch+8,2);nv::store16(scratch+12,(1u<<2)|(1u<<3)|(1u<<5));
        scratch[17]=110;scratch[18]=44;scratch[19]=2;scratch[20]=10;nv::store16(scratch+22,300);
        nv::store32(scratch+40,2);unsigned n=summary.passes?channel_count:summary.first_channels;
        // A world-only result after a short pass often needs more beacons.
        // Broaden once, then use the full allowed set on the final pass.
        if(summary.passes==1){
            if(focused&&summary.first_channels<12&&runtime->summary.firmware_country==0x3030&&n>12)n=12;
            summary.second_channels=n;
        }
        scratch[45]=n;
        for(unsigned i=0;i<n;++i){scratch[48+i*8+4]=selected[i];scratch[48+i*8+5]=1;}
        scratch[tail+2]=1; // one schedule iteration, no periodic scan.
        unsigned probe=tail+12,body=probe+16;
        nv::store16(scratch+probe+2,26); // syntactically valid template, never selected for TX.
        scratch[body]=0x40;
        for(unsigned i=0;i<6;++i){scratch[body+4+i]=255;scratch[body+10+i]=runtime->address[i];scratch[body+16+i]=255;}
        scratch[body+24]=0;scratch[body+25]=0;
        unsigned at=26;
        nv::store16(scratch+probe+4,at);nv::store16(scratch+probe+6,6);
        const uint8_t cck[6]={1,4,0x82,0x84,0x8b,0x96};for(unsigned i=0;i<6;++i)scratch[body+at++]=cck[i];
        nv::store16(scratch+probe+8,at);nv::store16(scratch+probe+10,10);
        const uint8_t ofdm[10]={1,8,0x8c,18,0x98,36,0xb0,72,96,108};for(unsigned i=0;i<10;++i)scratch[body+at++]=ofdm[i];
        nv::store16(scratch+probe+12,at);
        summary.started=true;return send(0x0d,1,tail+1220);
    }
    int notification(unsigned opcode,unsigned group,const uint8_t* p,unsigned bytes){
        if(opcode==0xc9&&group==0){
            if(bytes<4){++summary.malformed;return 1;}
            unsigned country=le16(p),first=country>>8,second=country&255,source=p[2];
            if(source<=7&&source!=6&&country!=0x5a5a&&((first>='A'&&first<='Z'&&second>='A'&&second<='Z')||country==0x3030)){
                mcc_hint=country;mcc_source=source;mcc_valid=true;++summary.mcc_updates;
                summary.last_hint_country=country;summary.last_hint_source=source;
            }return 1;
        }
        if(opcode==0x0f&&(group==0||group==1)){
            if(!summary.started)return 1;
            if(bytes!=16){transport->error(scan_invalid);return -1;}
            if(le32(p)!=active_uid)return 1;summary.status=p[6];
            if(summary.status!=1){transport->error(scan_failed);return -1;}summary.complete=true;return 1;
        }
        if(group)return 0;
        if(opcode==0xc0){
            phy_valid=false;
            if(bytes<68||p[1]>20){++summary.malformed;return 1;}
            phy_channel=le16(p+22);phy_system_time=le32(p+4);if(!allowed_channel(phy_channel))return 1;
            if(bool(le16(p+20)&1)!=(phy_channel<=14)){++summary.malformed;return 1;}
            unsigned energy=le32(p+28),best=256;
            for(unsigned i=0;i<3;++i){unsigned value=(energy>>(i*8))&255;if(value&&value<best)best=value;}
            phy_signal=best>127?-127:-(int)best;phy_valid=true;return 1;
        }
        if(opcode==0xc1){
            ++summary.frames;
            if(bytes<8){++summary.malformed;return 1;}unsigned size=le16(p);
            if(size>bytes-8||size<24){++summary.malformed;return 1;}
            if(le16(p+2)&0x2000){++summary.unsupported_padding;return 1;}
            unsigned status=le32(p+4+size);if((status&3)!=3){++summary.crc_dropped;return 1;}
            if(!freeze_table&&phy_valid&&table.observe(p+4,size,phy_channel,phy_signal,runtime->io.now_us()/1000)){++summary.beacons;summary.networks=table.count;}
            return 1;
        }
        return 0;
    }
    static int notify(void* context,unsigned opcode,unsigned group,const uint8_t* p,unsigned bytes){return ((Collector*)context)->notification(opcode,group,p,bytes);}
    bool run(Runtime& owner,Transport& control){
        runtime=&owner;transport=&control;table.clear();transport->result.stage=scan_setup;
        transport->notification_context=this;transport->notification_handler=notify;
        if(requested_passes!=1&&requested_passes!=3)return transport->error(scan_invalid);
        summary.domains[0]=owner.summary.firmware_country;
        if(!setup())return false;
        const uint64_t scan_start=owner.io.now_us();
        transport->began=scan_start;transport->deadline_us=requested_passes*7000000u;
        for(unsigned pass=0;pass<requested_passes;++pass){
            summary.started=false;
            if(pass&&!configure())return false;
            summary.complete=false;phy_valid=false;
            if(!start())return false;transport->result.stage=scan_wait;
            if(!transport->receive(0,0,0,&summary.complete,6000000,scan_timeout))return false;
            ++summary.passes;
            if(!pass&&first_pass)first_pass();
            if(requested_passes==3){
                for(unsigned window=0;window<10;++window){
                    if(!transport->listen(50000))return false;
                    if(focused&&mcc_valid&&mcc_hint==0x4341)break;
                }
            }
            bool hint=mcc_valid;uint16_t country=mcc_hint;unsigned source=mcc_source;mcc_valid=false;
            if(hint){if(!owner.regulatory(control,country,source))return false;}
            else if(!owner.regulatory(control))return false;
            summary.domains[pass+1]=owner.summary.firmware_country;
            summary.total_ms=(unsigned)((owner.io.now_us()-scan_start)/1000);
            if(!pass)summary.first_ms=summary.total_ms;
            // Finish only at a pass boundary after the country update.
            // Absent or ineligible targets still get the remaining passes.
            if(wanted&&pass+1<requested_passes){
                bool found=false;
                for(unsigned i=0;i<table.count&&!found;++i){
                    const auto& b=table.entries[i];
                    found=eligible(b)&&owner.client_allowed(b.channel)&&wanted(b);
                }
                if(found)break;
            }
        }
        // A firmware location update can arrive during the final MCC
        // command. Give it one bounded window before freezing eligibility.
        // Query the actual domain if there is no new firmware notification.
        if(requested_passes==3&&owner.country_mismatch()){
            if(!transport->listen(500000))return false;
            if(mcc_valid){
                uint16_t country=mcc_hint;unsigned source=mcc_source;mcc_valid=false;
                if(!owner.regulatory(control,country,source))return false;
            }else if(!owner.regulatory(control))return false;
        }
        summary.networks=table.count;
        for(unsigned i=0;i<table.count;++i){auto& entry=table.entries[i];
            summary.supported+=entry.security==net::wifi::Security::wpa2_ccmp;
            if(entry.advertised_country&&entry.advertised_country==owner.summary.firmware_country)++summary.domain_matches;
            if(entry.advertised_country==0x4341)++summary.country_match;
            else if(entry.advertised_country)++summary.country_other;else ++summary.country_absent;
            bool hidden=entry.hidden||!entry.ssid_length;
            bool security=entry.security!=net::wifi::Security::wpa2_ccmp||!entry.rsn_bytes;
            bool timing=entry.beacon_interval<16||!entry.dtim_period;
            bool rates=!entry.rate_count||entry.unsupported_basic_rate;
            bool allowed=owner.client_allowed(entry.channel);
            bool indoor=rt::indoor_primary(entry.channel);
            // Classify the channel separately so a bad beacon cannot hide
            // regulatory restrictions. Metadata failures can overlap.
            if(entry.channel>14){
                ++summary.seen5;
                summary.hidden5+=hidden;summary.security5+=security;
                summary.timing5+=timing;summary.rates5+=rates;
                unsigned index=rt::channel_index(entry.channel);
                unsigned flags=index<51?owner.nvm_flags[index]|owner.regulatory_flags[index]:0;
                if(flags&128)++summary.uniform5;
                if(allowed)++summary.allowed5;
                else if(rt::dfs_channel(entry.channel)||(flags&16))++summary.dfs5;
                else ++summary.map5;
            }else{
                ++summary.seen24;
                if(allowed)++summary.allowed24;
                if(hidden||security||timing||rates)++summary.metadata24;
                unsigned index=rt::channel_index(entry.channel);
                if(index<51&&((owner.nvm_flags[index]|owner.regulatory_flags[index])&128))++summary.uniform24;
            }
            entry.initial_join_allowed=false;
            if(!eligible(entry))continue;
            if(allowed){
                entry.initial_join_allowed=true;
                if(entry.channel>14)++summary.eligible5;else ++summary.eligible24;
                if(!indoor)continue;
                // Aggregate only. An AP's self-description never changes the station policy.
                ++summary.indoor_only;
                if(entry.advertised_country==0x4341&&entry.advertises_indoor)++summary.indoor_ca_hint;
            }
        }
        summary.finished=true;
        return true;
    }
    static bool continue_scan(void* context,Runtime& owner,Transport& control){return ((Collector*)context)->run(owner,control);}
};
}
#endif
