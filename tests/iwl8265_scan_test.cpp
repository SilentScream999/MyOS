#include "iwl8265_scan_fixture.h"
int main(int argc,char** argv){
    assert(argc==2);std::ifstream file(argv[1],std::ios::binary);std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)),{});
    fw::Image init{},operational{};rt::Metadata metadata{};assert(fw::parse(data.data(),data.size(),init)==fw::valid&&rt::parse(data.data(),data.size(),operational,metadata));
    assert(metadata.scan_channels==52&&metadata.scan_version==7&&metadata.scan_config_version==2);
    assert(metadata.has_api(30)&&metadata.station_version==10);
    for(unsigned mode=0;mode<22;++mode){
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
        if(mode==17)io.primary=36;
        if(mode==18)io.delayed_country=true;
        if(mode==19)io.stale_completion=true;
        if(mode==20)io.no_scan_complete=true;
        if(mode==21)io.later_radio=true;
        net::wifi::ScanCache cache;cache.begin(7);sc::Collector<Pci,ScanIo> collector(cache.table);
        if(mode>=17)collector.requested_passes=3;
        rt::Checkpoint<Pci,ScanIo> checkpoint(pci,io,selected,init,operational,selected_metadata,memory.data(),0x20000000,capacity,country);
        checkpoint.continuation_context=&collector;checkpoint.continuation=sc::Collector<Pci,ScanIo>::continue_scan;
        auto result=checkpoint.run();cache.finish(result.stage==fw::passed&&collector.summary.complete&&result.dma_disabled);
        // Three post-scan country windows and missing completion waits must
        // yield the CPU for their full duration, without extending timeouts.
        if(mode==17){
            const auto& s=collector.summary;
            assert(s.seen5==1&&s.map5==1&&!s.indoor_only&&!s.eligible5);
            assert(s.timing5==1&&s.rates5==1&&!s.hidden5&&!s.security5);
        }
        if(mode==17)assert(io.slept_us>=1500000&&io.slept_us<1510000);
        if(mode==1||mode==20)assert(io.slept_us>=6000000&&io.slept_us<6010000);
        if(mode==0||mode==2||mode==5||mode==8||mode==9||mode==10||mode==13||(mode>=17&&mode<=19)){
            assert(result.stage==fw::passed&&result.dma_disabled&&collector.summary.complete&&collector.summary.channels==36&&io.scans==(mode>=17?3u:1u));
            assert(collector.summary.passes==io.scans);
            if(mode==0){
                const auto& s=collector.summary;
                assert(s.seen24==1&&!s.allowed24&&s.metadata24==1&&!s.eligible24&&!s.uniform24);
            }
            assert(cache.table.count==(mode==2||mode==8?0u:1u));
            assert(checkpoint.summary.active==(mode==10||mode==18?20u:0u));
            assert(collector.summary.domains[0]==0x3030);
            assert(collector.summary.domains[io.scans]==checkpoint.summary.firmware_country);
            assert(collector.summary.domain_matches==(mode==10||mode==18?1u:0u));
            assert(collector.summary.country_match==cache.table.count&&collector.summary.country_other==0);
        }else assert(result.stage==fw::failed&&result.error&&!cache.table.count);
        if(mode==1||mode==4||mode==20)assert(result.error==fw::scan_timeout);
        if(mode==3||mode==7)assert(result.error==fw::scan_failed);
        if(mode==6)assert(result.error==fw::bad_notification);
        if(mode==11||mode==21)assert(result.error==fw::radio_blocked);
        if(mode==14||mode==15)assert(result.error==fw::scan_invalid&&!collector.summary.auxiliary&&collector.summary.last_command==0);
        if(mode==16)assert(result.error==fw::firmware_fault&&!collector.summary.auxiliary&&collector.summary.last_command==0x18&&io.scans==0);
        if(mode==12)assert(result.error==fw::stop_failed&&!result.dma_disabled);
        else{assert(result.dma_disabled);for(auto byte:memory)assert(!byte);}
    }
    {
        net::wifi::ScanCache cache;NetworkWifiScanQuery query{};query.version=NET_WIFI_SCAN_VERSION;
        assert(cache.query(7,query)==-3);cache.begin(7);assert(cache.query(7,query)==-2);
        auto frame=beacon();assert(cache.table.observe(frame.data(),frame.size(),6,-45,1));
        cache.table.entries[0].initial_join_allowed=true;cache.snapshot();
        NetworkWifiScanQuery early{};early.version=NET_WIFI_SCAN_PREVIEW_VERSION;
        assert(cache.query(7,query)==-2&&cache.query(8,early)==-2);
        cache.table.entries[0].signal_dbm=-60;
        assert(!cache.query(7,early)&&early.state==NET_WIFI_SCAN_BUSY&&early.entry.signal_dbm==-45);
        assert(!(early.entry.flags&NET_WIFI_BSS_INITIAL_JOIN));
        cache.finish(true);assert(!cache.preview_count&&!cache.preview[0].ssid_length);
        assert(!cache.query(7,early)&&early.state==NET_WIFI_SCAN_READY&&early.entry.signal_dbm==-60);
        assert(early.entry.flags&NET_WIFI_BSS_INITIAL_JOIN);
        assert(cache.query(8,query)==-2&&query.count==0);
        assert(cache.query(7,query)==0&&query.count==1&&query.entry.security==NET_WIFI_SECURITY_WPA2_CCMP);
        ++query.generation;assert(cache.query(7,query)==-6);query.generation=0;query.index=32;assert(cache.query(7,query)==-1);
        cache.release();assert(!cache.owner&&!cache.table.count&&cache.query(7,query)==-3);
    }
    puts("PASS: passive-only UMAC requests, auxiliary/PHY setup, CRC/bounds and completion checks, legacy ACKs, firmware-origin MCC hints, radio/timeout cleanup and owner-only private scan results");
}
