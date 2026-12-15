#include "iwl8265_runtime_fixture.h"
#include "wifi_scan_fixture.h"
#include "src/net/iwl8265_scan.h"
#include "src/net/wifi_scan_cache.h"
namespace sc=fw::scan;
struct ScanIo:RuntimeIo {
    bool scan_sent=false,no_scan_complete=false,bad_crc=false,bad_completion=false,wrong_uid=false,legacy=false,wrong_group=false;
    bool rejected_station=false,malformed_mpdu=false,early_completion=false,country_update=false,radio_off=false,fail_stop=false,station_fault=false;
    unsigned scans=0,configs=0,contexts=0;bool phy_ready=false,legacy_station=false;
    ScanIo(Pci& pci,const fw::Image& init,const fw::Image& operational,std::vector<uint8_t>& bytes,uint64_t address):
        RuntimeIo(pci,init,operational,bytes,address){world=true;}
    void observations(){
        if(radio_off)blocked=true;
        std::vector<uint8_t> phy(68);nv::store16(phy.data()+20,1);nv::store16(phy.data()+22,6);put(phy,28,45);
        packet(0xc0,0,0x80,0,phy);
        auto frame=beacon();std::vector<uint8_t> mpdu(frame.size()+8);nv::store16(mpdu.data(),frame.size());
        memcpy(mpdu.data()+4,frame.data(),frame.size());put(mpdu,4+frame.size(),bad_crc?0:3);
        if(malformed_mpdu)nv::store16(mpdu.data(),65535);
        packet(0xc1,0,0x80,0,mpdu);
        if(country_update){std::vector<uint8_t> hint(4);nv::store16(hint.data(),0x4341);hint[2]=5;packet(0xc9,0,0x80,0,hint);}
        if(!no_scan_complete){std::vector<uint8_t> complete(16);put(complete,0,wrong_uid?1:0);complete[6]=bad_completion?2:1;packet(0x0f,1,0x80,0,complete);}
    }
    void write(unsigned at,uint32_t value){
        const uint8_t* bytes=memory.data()+nv::command_buffer;unsigned code=bytes[0],group=bytes[1];
        bool scan_command=code==0x1d||code==0x18||code==8||code==0x77||code==0x0c||code==0x0d||(code==0xc8&&scan_sent);
        if(at!=0x460||!(value&255)||!scan_command){RuntimeIo::write(at,value);return;}
        Io::write(at,value);assert(regular&&scheduler_ready&&((value>>8)&255)==9);++extra_commands;
        unsigned index=bytes[2],header=group?8:4;const uint8_t* p=bytes+header;
        const uint8_t* descriptor=memory.data()+fw::tx_descriptors+9*fw::tx_ring_bytes+index*128;
        unsigned length=(fw::le16(descriptor+8)>>4)-header;
        std::vector<uint8_t> response;
        if(code==0x1d){assert(!group&&length==12&&p[1]==1&&p[3]==15&&p[4]==1&&p[6]==5&&p[7]==64);}
        else if(code==0x18){
            assert(!group&&length==(legacy_station?44u:48u)&&fw::le16(p+2)==65535&&fw::le32(p+4)==4&&p[16]==1&&fw::le32(p+40)==(1u<<15));
            assert(p[35]==(legacy_station?0:4));
            if(!legacy_station)assert(!fw::le32(p+44));
            if(station_fault){registers[8/4]|=1u<<25;return;}
            response=words({rejected_station?2u:1u});
        }else if(code==8){assert(!group&&length==36&&fw::le32(p)==contexts++&&fw::le32(p+4)==1&&p[16]==1&&p[17]==1);}
        else if(code==0x77){assert(!group&&length==4&&!fw::le32(p));}
        else if(code==0x0c){
            assert(group==1&&length==88);++configs;unsigned flags=fw::le32(p);
            assert(!(flags&8)&&((flags>>26)&63)==15&&p[24]==0&&p[25]==110&&p[34]==1&&p[35]==0);
            for(unsigned i=0;i<15;++i)assert(rt::host_channel(p[36+i]));
            for(unsigned i=15;i<52;++i)assert(!p[36+i]);
        }else if(code==0x0d){
            assert(group==1&&length==1684&&configs==1&&contexts==3);++scans;scan_sent=true;
            assert(fw::le32(p+4)==0&&fw::le16(p+12)==44&&p[16]==0&&p[17]==110&&p[44]==0&&p[45]==15);
            for(unsigned i=0;i<52;++i){assert(!fw::le32(p+48+i*8));if(i<15)assert(rt::host_channel(p[48+i*8+4])&&p[48+i*8+5]==1);}
            unsigned tail=48+52*8;assert(p[tail+2]==1&&fw::le16(p+tail)==0);
            for(unsigned i=tail+540;i<length;++i)assert(p[i]==0); // no directed SSIDs.
        }else if(code==0xc8){
            assert(!group&&length==28&&fw::le16(p)==(country_update?0x4341:0x5a5a)&&p[2]==(country_update?5:0x10));
            response.resize(220);put(response,0,1);nv::store16(response.data()+4,country_update?0x4341:0x3030);put(response,12,51);
            for(unsigned i=0;i<51;++i)put(response,16+i*4,9);
            if(fail_stop)pci.reject_stop=true;
        }else assert(false);
        if(code==0x0d&&early_completion)observations();
        packet(code,wrong_group&&code==0x0c?2:legacy&&group==1?0:group,9,index,response);
        if(code==0x0d&&!early_completion)observations();
    }
};
int main(int argc,char** argv){
    assert(argc==2);std::ifstream file(argv[1],std::ios::binary);std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)),{});
    fw::Image init{},operational{};rt::Metadata metadata{};assert(fw::parse(data.data(),data.size(),init)==fw::valid&&rt::parse(data.data(),data.size(),operational,metadata));
    assert(metadata.scan_channels==52&&metadata.scan_version==7&&metadata.scan_config_version==2);
    assert(metadata.has_api(30)&&metadata.station_version==10);
    for(unsigned mode=0;mode<17;++mode){
        Pci pci;unsigned capacity=rt::allocation_bytes(init,operational);std::vector<uint8_t> memory(capacity);
        ScanIo io(pci,init,operational,memory,0x20000000);auto selected=device();char country[2]={'C','A'};
        if(mode==1)io.no_scan_complete=true;
        if(mode==2)io.bad_crc=true;
        if(mode==3)io.bad_completion=true;
        if(mode==4)io.wrong_uid=true;
        if(mode==5)io.legacy=true;
        if(mode==6)io.wrong_group=true;
        if(mode==7)io.rejected_station=true;
        if(mode==8)io.malformed_mpdu=true;
        if(mode==9)io.early_completion=true;
        if(mode==10)io.country_update=true;
        if(mode==11)io.radio_off=true;
        if(mode==12)io.fail_stop=true;
        auto selected_metadata=metadata;
        if(mode==13){selected_metadata.api[0]&=~(1u<<30);selected_metadata.station_version=7;io.legacy_station=true;}
        if(mode==14)selected_metadata.station_version=7;
        if(mode==15)selected_metadata.station_version=11;
        if(mode==16)io.station_fault=true;
        net::wifi::ScanCache cache;cache.begin(7);sc::Collector<Pci,ScanIo> collector(cache.table);
        rt::Checkpoint<Pci,ScanIo> checkpoint(pci,io,selected,init,operational,selected_metadata,memory.data(),0x20000000,capacity,country);
        checkpoint.continuation_context=&collector;checkpoint.continuation=sc::Collector<Pci,ScanIo>::continue_scan;
        auto result=checkpoint.run();cache.finish(result.stage==fw::passed&&collector.summary.complete&&result.dma_disabled);
        if(mode==0||mode==2||mode==5||mode==8||mode==9||mode==10||mode==13){
            assert(result.stage==fw::passed&&result.dma_disabled&&collector.summary.complete&&collector.summary.channels==15&&io.scans==1);
            assert(cache.table.count==(mode==2||mode==8?0u:1u));
            assert(checkpoint.summary.active==(mode==10?15u:0u));
        }else assert(result.stage==fw::failed&&result.error&&!cache.table.count);
        if(mode==1||mode==4)assert(result.error==fw::scan_timeout);
        if(mode==3||mode==7)assert(result.error==fw::scan_failed);
        if(mode==6)assert(result.error==fw::bad_notification);
        if(mode==11)assert(result.error==fw::radio_blocked);
        if(mode==14||mode==15)assert(result.error==fw::scan_invalid&&!collector.summary.auxiliary&&collector.summary.last_command==0);
        if(mode==16)assert(result.error==fw::firmware_fault&&!collector.summary.auxiliary&&collector.summary.last_command==0x18&&io.scans==0);
        if(mode==12)assert(result.error==fw::stop_failed&&!result.dma_disabled);
        else{assert(result.dma_disabled);for(auto byte:memory)assert(!byte);}
    }
    {
        net::wifi::ScanCache cache;NetworkWifiScanQuery query{};query.version=NET_WIFI_SCAN_VERSION;
        assert(cache.query(7,query)==-3);cache.begin(7);assert(cache.query(7,query)==-2);
        auto frame=beacon();assert(cache.table.observe(frame.data(),frame.size(),6,-45,1));cache.finish(true);
        assert(cache.query(8,query)==-2&&query.count==0);
        assert(cache.query(7,query)==0&&query.count==1&&query.entry.security==NET_WIFI_SECURITY_WPA2_CCMP);
        ++query.generation;assert(cache.query(7,query)==-6);query.generation=0;query.index=32;assert(cache.query(7,query)==-1);
        cache.release();assert(!cache.owner&&!cache.table.count&&cache.query(7,query)==-3);
    }
    puts("PASS: passive-only UMAC requests, auxiliary/PHY setup, CRC/bounds and completion checks, legacy ACKs, firmware-origin MCC hints, radio/timeout cleanup and owner-only private scan results");
}
