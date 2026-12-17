#ifndef WYZAR_IWL8265_RUNTIME_H
#define WYZAR_IWL8265_RUNTIME_H
#include "iwl8265_nvm.h"
// 8000-family calibration/operational protocol adapted from FreeBSD 14.2
// iwm. BSD/ISC notices are in third_party/iwl8265/DRIVER-NOTICES.txt.
// This bounded checkpoint stops after regulatory discovery, before scanning.
namespace net::iwl8265::fw::runtime {
namespace nv=net::iwl8265::fw::nvm;
struct Metadata {
    uint32_t flow[2]{},event[2]{},api[4]{},capability[4]{};
    unsigned scan_channels=0,scan_version=0,scan_config_version=0,station_version=0,quota_version=0;
    unsigned association_versions[7]{}; // PHY, TX, SCD, MAC, time event, binding, Smart FIFO.
    bool has_api(unsigned bit)const{return bit<128&&(api[bit/32]&(1u<<(bit%32)));}
    bool has_capability(unsigned bit)const{return bit<128&&(capability[bit/32]&(1u<<(bit%32)));}
};
inline bool parse(const uint8_t* bytes,size_t size,Image& operational,Metadata& metadata){
    metadata={};if(fw::parse(bytes,size,operational,19)!=valid)return false;
    unsigned calibration=0,apis=0,capabilities=0;
    for(size_t at=88;at<size;){
        unsigned kind=le32(bytes+at),length=le32(bytes+at+4);at+=8;
        const uint8_t* p=bytes+at;at+=((size_t)length+3)&~(size_t)3;
        if(kind==22){
            if(length!=12)return false;unsigned type=le32(p);
            if(type>2||(calibration&(1u<<type)))return false;calibration|=1u<<type;
            if(type<2){metadata.flow[type]=le32(p+4);metadata.event[type]=le32(p+8);}
        }else if(kind==29||kind==30){
            if(length!=8)return false;unsigned index=le32(p);if(index>=4)return false;
            unsigned& seen=kind==29?apis:capabilities;if(seen&(1u<<index))return false;seen|=1u<<index;
            (kind==29?metadata.api:metadata.capability)[index]=le32(p+4);
        }else if(kind==31){if(length!=4||metadata.scan_channels)return false;metadata.scan_channels=le32(p);
        }else if(kind==48){if(length%4)return false;
            for(unsigned i=0;i<length;i+=4)if(p[i+1]==0){
                if(p[i]==0x6a&&p[i+2]!=1)return false;
                if(p[i]==0x0c)metadata.scan_config_version=p[i+2];
                if(p[i]==0x0d)metadata.scan_version=p[i+2];
                if(p[i]==0x18)metadata.station_version=p[i+2];
                if(p[i]==0x2c)metadata.quota_version=p[i+2];
                const uint8_t association_commands[7]={8,0x1c,0x1d,0x28,0x29,0x2b,0xd1};
                for(unsigned j=0;j<7;++j)if(p[i]==association_commands[j])metadata.association_versions[j]=p[i+2];
            }
        }
    }
    return (calibration&3)==3&&metadata.flow[1]&&metadata.has_capability(1)&&metadata.has_capability(73);
}
constexpr unsigned database_slots=34,database_bytes=database_slots*4096;
constexpr unsigned channels[51]={1,2,3,4,5,6,7,8,9,10,11,12,13,14,
    36,40,44,48,52,56,60,64,68,72,76,80,84,88,92,96,
    100,104,108,112,116,120,124,128,132,136,140,144,149,153,157,161,165,169,173,177,181};
// Canadian 20 MHz primary channels. Discovery is passive even where
// active scanning is permitted. Never use the RF channel as an NVM index.
constexpr unsigned survey_count=36;
constexpr bool host_channel(unsigned c){
    return (c>=1&&c<=11)||((c%4)==0&&((c>=36&&c<=64)||(c>=100&&c<=144)))||
           (c>=149&&c<=165&&(c-149)%4==0);
}
constexpr unsigned channel_index(unsigned c){
    for(unsigned i=0;i<51;++i)if(channels[i]==c)return i;
    return 51;
}
constexpr bool dfs_channel(unsigned c){return c>=52&&c<=144;}
constexpr bool indoor_primary(unsigned c){return c>=36&&c<=48&&c%4==0;}
// Managed station candidates only. Never use for probes, IBSS or AP creation.
constexpr bool client_channel(unsigned c,unsigned nvm,unsigned fw){
    // The AP selects the operating channel. Intel's UNIFORM flag does
    // not prohibit a managed station from joining an existing BSS.
    if(!host_channel(c)||dfs_channel(c)||((nvm|fw)&16))return false;
    if(c<=11)return !(32&(nvm|fw))&&(nvm&fw&0x109)==0x109;
    // Keep the indoor-only designation for 36-48. The existing AP must
    // be heard on this channel before authentication. Unexpected indoor
    // restrictions outside that range stay excluded.
    if(((nvm|fw)&32)&&!indoor_primary(c))return false;
    // ACTIVE controls active scans. A station on a non-DFS channel must
    // still receive a fresh matching beacon before its first transmission.
    return (nvm&fw&0x101)==0x101;
}
struct Summary {
    bool reused=false,cold_retry=false;
    bool init_alive=false,nvm_valid=false,calibrated=false,operational_alive=false,operational_paging=false,replayed=false,regulatory_ready=false;
    unsigned records=0,bytes=0,replay_commands=0,commands=0,phase=0,scannable=0,active=0,regulatory_status=0;
    unsigned last_command=0,last_db_type=0,last_db_size=0,last_db_group=0,regulatory_bytes=0,regulatory_channels=0;
    uint16_t firmware_country=0;
    unsigned firmware_source=0,firmware_capabilities=0;
    uint16_t valid_mask=0,firmware_active_mask=0,nvm_active_mask=0,width20_mask=0,nvm_width20_mask=0,restricted_mask=0;
};
struct Database {
    uint8_t* memory;uint16_t sizes[database_slots]{};unsigned records=0,bytes=0;
    explicit Database(uint8_t* p):memory(p){}
    bool add(const uint8_t* p,unsigned length){
        if(!p||length<4)return false;unsigned type=le16(p),size=le16(p+2),slot;
        if(!size||size>4084||size>length-4)return false;
        if(type==1||type==2)slot=type-1;
        else if(type==4||type==5){if(size<2)return false;unsigned group=le16(p+4);if(group>=16)return false;slot=(type==4?2:18)+group;}
        else return false;
        if(!sizes[slot])++records;bytes-=sizes[slot];sizes[slot]=size+4;bytes+=sizes[slot];
        for(unsigned i=0;i<size+4;++i)memory[slot*4096+i]=p[i];return true;
    }
    bool complete()const{
        if(!sizes[0]||!sizes[1]||!sizes[2]||!sizes[18])return false;
        for(unsigned which=0;which<2;++which){unsigned begin=which?18:2;bool gap=false;
            for(unsigned i=begin;i<begin+16;++i){if(!sizes[i])gap=true;else if(gap)return false;}}
        return true;
    }
};
inline unsigned allocation_bytes(const Image& init,const Image& operational){
    unsigned first=nv::allocation_bytes(init),second=nv::allocation_bytes(operational);
    return first&&second?(first>second?first:second)+database_bytes:0;
}
// One worker owns this transfer between verified shutdown and the next
// managed start. No DMA descriptors, firmware country or link keys survive.
struct CalibrationTransfer {
    const NetworkDevice* device=nullptr;
    const Image *init=nullptr,*operational=nullptr;
    nv::Summary nvm{};
    uint16_t sizes[database_slots]{},flags[51]{};
    uint8_t address[6]{},records[database_bytes]{};
    void clear(){
        device=nullptr;init=operational=nullptr;nvm={};
        for(auto& c:address)c=0;
        for(auto& f:flags)f=0;
        for(unsigned i=0;i<database_slots;++i){
            if(sizes[i])for(unsigned j=0;j<4096;++j)records[i*4096+j]=0;
            sizes[i]=0;
        }
    }
};
template<class Pci,class Io> struct Checkpoint {
    using Transport=nv::Readout<Pci,Io>;
    Pci& pci;Io& io;const NetworkDevice& device;const Image& init;const Image& operational;const Metadata& metadata;
    uint8_t* memory;uint64_t physical;unsigned capacity;char country[2];
    Summary summary{};nv::Summary nvm{};BootResult result{};
    uint8_t address[6]{};uint16_t nvm_flags[51]{},regulatory_flags[51]{};
    CalibrationTransfer* transfer=nullptr;
    bool (*handoff_requested)()=nullptr;
    bool restore(Database& db){
        auto& t=*transfer;
        if(t.device!=&device||t.init!=&init||t.operational!=&operational||
           !t.nvm.configuration_valid||!t.nvm.address_valid)return false;
        for(unsigned i=0;i<database_slots;++i)if(t.sizes[i]){
            if(t.sizes[i]>4088||!db.add(t.records+4096*i,t.sizes[i])||db.sizes[i]!=t.sizes[i])return false;
        }
        if(!db.complete())return false;
        nvm=t.nvm;
        for(unsigned i=0;i<51;++i)nvm_flags[i]=t.flags[i];
        for(unsigned i=0;i<6;++i)address[i]=t.address[i];
        summary.reused=summary.calibrated=summary.nvm_valid=true;
        summary.records=db.records;summary.bytes=db.bytes;
        return true;
    }
    void save(const Database& db){
        auto& t=*transfer;
        t.init=&init;t.operational=&operational;t.nvm=nvm;
        for(unsigned i=0;i<51;++i)t.flags[i]=nvm_flags[i];
        for(unsigned i=0;i<6;++i)t.address[i]=address[i];
        for(unsigned i=0;i<database_slots;++i){
            t.sizes[i]=db.sizes[i];
            for(unsigned j=0;j<db.sizes[i];++j)t.records[4096*i+j]=db.memory[4096*i+j];
        }
        t.device=&device;
    }
    bool country_mismatch()const{
        unsigned domain=summary.firmware_country;
        return domain&&domain!=0x3030&&domain!=0x4341;
    }
    bool client_allowed(unsigned c)const{
        unsigned i=channel_index(c);
        return summary.firmware_country==0x4341&&i<51&&(c<=11?nvm.band24:nvm.band5)&&
               client_channel(c,nvm_flags[i],regulatory_flags[i]);
    }
    Transport* active=nullptr;Database* database=nullptr;bool complete_notification=false;
    void* continuation_context=nullptr;
    bool (*continuation)(void*,Checkpoint&,Transport&)=nullptr;
    Checkpoint(Pci& p,Io& access,const NetworkDevice& d,const Image& first,const Image& second,const Metadata& meta,
        uint8_t* bytes,uint64_t base,unsigned size,const char* alpha2):pci(p),io(access),device(d),init(first),operational(second),metadata(meta),
        memory(bytes),physical(base),capacity(size),country{alpha2?alpha2[0]:(char)0,alpha2?alpha2[1]:(char)0}{}
    int notification(unsigned opcode,unsigned group,const uint8_t* data,unsigned length){
        if(group||(opcode!=0x6b&&opcode!=4))return 0;
        if(opcode==0x6b){
            if(length>=4){summary.last_db_type=le16(data);summary.last_db_size=le16(data+2);
                if((summary.last_db_type==4||summary.last_db_type==5)&&length>=6)summary.last_db_group=le16(data+4);}
            if(complete_notification||!database->add(data,length)){active->error(calibration_invalid);return -1;}
            summary.records=database->records;summary.bytes=database->bytes;
        }
        else if(opcode==4){if(length>4||!database->complete()){active->error(calibration_invalid);return -1;}complete_notification=true;}
        return 1;
    }
    static int notify(void* context,unsigned opcode,unsigned group,const uint8_t* data,unsigned length){
        return ((Checkpoint*)context)->notification(opcode,group,data,length);
    }
    bool send(Transport& transport,unsigned opcode,const uint8_t* data,unsigned length){
        if(!data)return transport.error(command_rejected);
        bool allowed=(opcode==0x98&&length==4)||(opcode==0x6a&&length==12)||
            (opcode==0x9b&&length==8)||(opcode==0xc8&&length==28)||
            (opcode==0x6c&&length>=5&&length<=4088&&le16(data+2)==length-4);
        if(!allowed)return transport.error(command_rejected);
        summary.last_command=opcode;
        uint32_t control;if(!transport.read(gp,control))return false;
        if(!(control&radio_enabled))return transport.error(radio_blocked);
        return transport.send_command(opcode,0,data,length);
    }
    bool antenna_phy(Transport& transport,bool regular,bool configure_antenna=true){
        uint8_t antenna[4]{};nv::store32(antenna,nvm.tx_antennas);
        if(configure_antenna&&!send(transport,0x98,antenna,sizeof(antenna)))return false;
        uint8_t phy[12]{};
        uint32_t configuration=(init.phy&~0x00ff0000u)|(nvm.tx_antennas<<16)|(nvm.rx_antennas<<20);
        nv::store32(phy,configuration);nv::store32(phy+4,metadata.flow[regular?0:1]);nv::store32(phy+8,metadata.event[regular?0:1]);
        return send(transport,0x6a,phy,sizeof(phy));
    }
    bool calibrate(Transport& transport,Database& db){
        active=&transport;database=&db;transport.notification_context=this;transport.notification_handler=notify;
        transport.result.stage=calibration_start;
        if(!antenna_phy(transport,false))return false;
        transport.result.stage=calibration_wait;
        if(!transport.receive(0,0,0,&complete_notification,3000000,calibration_timeout))return false;
        summary.calibrated=true;summary.records=db.records;summary.bytes=db.bytes;return true;
    }
    bool regulatory(Transport& transport,uint16_t country_hint=0x5a5a,int source_hint=-1){
        transport.result.stage=regulatory_setup;uint8_t request[28]{};
        // Query the firmware-selected domain, as upstream does. A host country
        // is an additional restriction, never a forged BIOS/cellular location
        // or an OEM MCC test-mode request.
        unsigned source=metadata.has_api(9)||metadata.has_capability(29)?0x10:0;
        if(source_hint>=0){
            unsigned first=country_hint>>8,second=country_hint&255;
            bool valid_country=country_hint==0x3030||(first>='A'&&first<='Z'&&second>='A'&&second<='Z');
            if(source_hint>7||source_hint==6||country_hint==0x5a5a||!valid_country)return transport.error(regulatory_invalid);
            source=source_hint;
        }else if(country_hint!=0x5a5a)return transport.error(regulatory_invalid);
        summary.scannable=summary.active=0;summary.regulatory_ready=false;
        summary.valid_mask=summary.firmware_active_mask=summary.nvm_active_mask=summary.width20_mask=summary.nvm_width20_mask=summary.restricted_mask=0;
        nv::store16(request,country_hint);request[2]=source;
        if(!send(transport,0xc8,request,sizeof(request)))return false;
        const uint8_t* p=memory+nv::reply_buffer;unsigned length=transport.response_length;
        summary.regulatory_bytes=length;
        if(length<16)return transport.error(regulatory_invalid);
        summary.regulatory_status=le32(p);summary.firmware_country=le16(p+4);unsigned count=le32(p+12);summary.regulatory_channels=count;
        summary.firmware_capabilities=p[6];summary.firmware_source=p[7];
        unsigned first=summary.firmware_country>>8,second=summary.firmware_country&255;
        bool world=summary.firmware_country==0||summary.firmware_country==0x3030;
        if(summary.regulatory_status>1||(!world&&(!(first>='A'&&first<='Z')||!(second>='A'&&second<='Z')))||
           count!=51||length!=16+count*4)return transport.error(regulatory_invalid);
        for(unsigned i=0;i<count;++i){
            uint32_t flags=le32(p+16+i*4);if(flags>65535)return transport.error(regulatory_invalid);
            regulatory_flags[i]=(uint16_t)flags;
            if(host_channel(channels[i])&&channels[i]<=48){ // original diagnostic mask layout
                unsigned bit=channels[i]<=11?channels[i]-1:11+(channels[i]-36)/4;
                if(flags&1)summary.valid_mask|=1u<<bit;
                if(flags&8)summary.firmware_active_mask|=1u<<bit;
                if(nvm_flags[i]&8)summary.nvm_active_mask|=1u<<bit;
                if(flags&256)summary.width20_mask|=1u<<bit;
                if(nvm_flags[i]&256)summary.nvm_width20_mask|=1u<<bit;
                if(indoor_primary(channels[i])||((flags|nvm_flags[i])&(16|32)))summary.restricted_mask|=1u<<bit;
            }
            bool band=channels[i]<=14?nvm.band24:nvm.band5;
            if(band&&host_channel(channels[i])&&(nvm_flags[i]&1)&&(flags&1)){
                ++summary.scannable;
                // World/unknown firmware location cannot authorize TX here.
                if(!dfs_channel(channels[i])&&summary.firmware_country==0x4341&&(flags&(1u<<3))&&(nvm_flags[i]&(1u<<3))&&
                   !((flags|nvm_flags[i])&(1u<<4)))++summary.active;
            }
        }
        if(!summary.scannable)return transport.error(regulatory_invalid);
        summary.regulatory_ready=true;return true;
    }
    void erase(){
        if(memory)for(unsigned i=0;i<capacity;++i)((volatile uint8_t*)memory)[i]=0;
        for(unsigned i=0;i<6;++i)((volatile uint8_t*)address)[i]=0;
        for(unsigned i=0;i<51;++i){nvm_flags[i]=0;regulatory_flags[i]=0;}
    }
    BootResult run(){
        auto finished=run_once();
        // Only retry startup before a scan or association can have run.
        if(!summary.reused||summary.regulatory_ready||!finished.dma_disabled||
           (finished.error!=command_rejected&&finished.error!=command_timeout&&
            finished.error!=alive_timeout&&finished.error!=firmware_fault))return finished;
        result={};summary={};summary.cold_retry=true;nvm={};
        return run_once();
    }
    BootResult run_once(){
        unsigned span=nv::allocation_bytes(init),second=nv::allocation_bytes(operational);
        if(second>span)span=second;
        if(!memory||!physical||!span||capacity<span+database_bytes||physical>((1ull<<36)-capacity)||
           country[0]!='C'||country[1]!='A'||!metadata.flow[1]||!metadata.has_capability(1)||!metadata.has_capability(73)){
            result.error=runtime_metadata;result.last_stage=validating;result.stage=failed;return result;
        }
        for(unsigned i=span;i<capacity;++i)memory[i]=0;Database db(memory+span);
        bool reused=transfer&&restore(db);
        if(transfer)transfer->clear();
        if(!reused){
            db=Database(memory+span);
            Transport first(pci,io,device,init,memory,physical,nv::allocation_bytes(init));first.reply_limit=4088;first.enforce_radio=true;
            bool good=first.start()&&first.initialize_commands()&&first.configure_paging()&&first.read_essential(address);
            summary.init_alive=first.result.alive;nvm=first.summary;summary.nvm_valid=nvm.configuration_valid;
            if(good){for(unsigned i=0;i<51;++i)nvm_flags[i]=le16(memory+nv::section_capacity+i*2);good=calibrate(first,db);}
            summary.commands=first.summary.commands;result=first.finish(good);
            if(result.stage!=passed){if(result.dma_disabled)erase();return result;}
        }
        unsigned init_commands=summary.commands;
        summary.phase=1;
        Transport regular(pci,io,device,operational,memory,physical,nv::allocation_bytes(operational));regular.reply_limit=4088;regular.enforce_radio=true;
        bool good=regular.start()&&regular.initialize_commands()&&regular.configure_paging();summary.operational_alive=regular.result.alive;summary.operational_paging=regular.summary.paging_ready;
        if(good){
            regular.result.stage=calibration_replay;uint8_t coexistence[8]{};nv::store32(coexistence,3);nv::store32(coexistence+4,16);
            good=send(regular,0x9b,coexistence,sizeof(coexistence));
            uint8_t antenna[4]{};nv::store32(antenna,nvm.tx_antennas);good=good&&send(regular,0x98,antenna,sizeof(antenna));
            for(unsigned i=0;good&&i<database_slots;++i)if(db.sizes[i]){good=send(regular,0x6c,db.memory+i*4096,db.sizes[i]);if(good)++summary.replay_commands;}
            summary.replayed=good;
            if(good)good=antenna_phy(regular,true,false)&&regulatory(regular);
        }
        summary.commands+=regular.summary.commands;
        if(good&&continuation)good=continuation(continuation_context,*this,regular);
        // A continuation may issue more serialized control commands.
        summary.commands=init_commands+regular.summary.commands;
        bool exposed=result.dma_exposed;result=regular.finish(good);result.dma_exposed|=exposed;
        if(result.dma_disabled&&result.stage==passed&&transfer&&handoff_requested&&handoff_requested())save(db);
        if(result.dma_disabled)erase();return result;
    }
};
}
#endif
