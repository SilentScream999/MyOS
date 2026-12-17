#include "iwl8265_runtime_fixture.h"
int main(int argc,char** argv){
    static_assert(rt::channel_index(36)==14&&rt::channel_index(149)==42&&rt::channel_index(165)==46);
    static_assert(rt::client_channel(40,0x181,0x121));
    static_assert(rt::client_channel(44,0x121,0x101));
    static_assert(rt::client_channel(48,0x101,0x101));
    static_assert(!rt::client_channel(40,0x181,0x131));
    static_assert(!rt::client_channel(40,0x181,0x120));
    static_assert(!rt::client_channel(40,0x081,0x121));
    static_assert(rt::client_channel(36,0x121,0x121));
    static_assert(rt::client_channel(165,0x101,0x109));
    static_assert(rt::client_channel(149,0x181,0x101));
    static_assert(rt::client_channel(149,0x101,0x181));
    static_assert(rt::client_channel(6,0x189,0x189));
    static_assert(!rt::client_channel(6,0x189,0x181));
    static_assert(rt::client_channel(36,0x181,0x181));
    static_assert(!rt::client_channel(149,0x181,0x1a1));
    static_assert(!rt::client_channel(149,0x181,0x191));
    static_assert(!rt::client_channel(149,0x181,0x081));
    static_assert(!rt::client_channel(100,0x181,0x181));
    static_assert(!rt::client_channel(149,0x109,0x111));
    static_assert(!rt::client_channel(149,0x109,0x001));
    static_assert(!rt::client_channel(149,0x100,0x109));
    static_assert(!rt::client_channel(149,0x121,0x109));
    static_assert(!rt::client_channel(52,0x109,0x109));
    static_assert(!rt::client_channel(144,0x109,0x109));
    static_assert(!rt::client_channel(169,0x109,0x109));
    static_assert(!rt::client_channel(6,0x101,0x109));
    assert(argc==2);std::ifstream file(argv[1],std::ios::binary);assert(file);
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)),{});fw::Image init{},operational{};rt::Metadata metadata{};
    assert(fw::parse(data.data(),data.size(),init)==fw::valid&&rt::parse(data.data(),data.size(),operational,metadata));
    assert(operational.count==12&&operational.cpu_split==4&&metadata.flow[1]==0x1b8e00db);
    assert(metadata.has_api(9)&&metadata.has_capability(1)&&metadata.has_capability(73));
    // Transfer only validated INIT state. A fresh firmware domain is required
    // even when the prior connection was already operating in Canada.
    for(unsigned mode=0;mode<5;++mode){
        auto selected=device();char country[2]={'C','A'};
        unsigned capacity=rt::allocation_bytes(init,operational);
        std::vector<uint8_t> memory(capacity);
        rt::CalibrationTransfer transfer{};
        Pci first;RuntimeIo a(first,init,operational,memory,0x20000000);
        a.stop_runtime_failure=mode==4;
        rt::Checkpoint<Pci,RuntimeIo> cold(first,a,selected,init,operational,metadata,memory.data(),0x20000000,capacity,country);
        cold.transfer=&transfer;cold.handoff_requested=[](){return true;};
        auto result=cold.run();
        if(mode==4){assert(!result.dma_disabled&&!transfer.device);continue;}
        assert(result.stage==fw::passed&&transfer.device&&cold.summary.firmware_country==0x4341);
        for(auto byte:memory)assert(!byte);
        if(mode==1)transfer.sizes[0]=4095;
        if(mode==2)transfer.operational=nullptr;
        Pci second;RuntimeIo b(second,init,operational,memory,0x20000000);
        b.world=true;
        if(mode==0||mode==3){
            b.warm_first=b.regular=true;b.current_image=&operational;
            b.reject_replay=mode==3;
        }
        rt::Checkpoint<Pci,RuntimeIo> next(second,b,selected,init,operational,metadata,memory.data(),0x20000000,capacity,country);
        next.transfer=&transfer;
        result=next.run();
        assert(result.stage==fw::passed&&result.dma_disabled&&!transfer.device);
        assert(next.summary.reused==(mode==0)&&next.summary.cold_retry==(mode==3));
        assert((!b.nvm_reads)==(mode==0)&&next.summary.replay_commands==4);
        assert(next.summary.firmware_country==0x3030&&!next.summary.active);
        for(auto byte:memory)assert(!byte);
        for(auto byte:transfer.records)assert(!byte);
    }
    for(unsigned mode=0;mode<22;++mode){
        Pci pci;unsigned capacity=rt::allocation_bytes(init,operational);std::vector<uint8_t> memory(capacity,0xa5);
        RuntimeIo io(pci,init,operational,memory,0x20000000);auto selected=device();char country[2]={'C','A'};
        if(mode==1)io.no_complete=true;
        if(mode==2)io.bad_db=true;
        if(mode==3)io.incomplete_db=true;
        if(mode==4)io.bad_regulatory=true;
        if(mode==5)io.world=true;
        if(mode==6)io.reject_replay=true;
        if(mode==7)io.early_complete=true;
        if(mode==8)io.missing_runtime_alive=true;
        if(mode==9)io.block_runtime=true;
        if(mode==10)country[0]='X';
        if(mode==11)pci.reject_stop=true;
        if(mode==12)io.block_calibration=true;
        if(mode==13)io.stop_runtime_failure=true;
        if(mode==14)io.short_regulatory=true;
        if(mode==15)io.no_channels=true;
        if(mode==16)io.bad_country=true;
        if(mode==17)io.groups=3;
        if(mode==18)io.large_record=true;
        if(mode==19)io.dfs=true;
        if(mode==20)io.notification_queue=0;
        if(mode==21)io.notification_queue=9;
        rt::Checkpoint<Pci,RuntimeIo> checkpoint(pci,io,selected,init,operational,metadata,memory.data(),0x20000000,capacity,country);
        auto result=checkpoint.run();auto summary=checkpoint.summary;
        if(mode==0||mode==5||mode==7||mode>=17){
            if(result.stage!=fw::passed)fprintf(stderr,"runtime model mode %u failed: error %u stage %u phase %u, records %u replay %u, NVM %u alive %u/%u\n",
                mode,result.error,result.last_stage,summary.phase,summary.records,summary.replay_commands,summary.nvm_valid,summary.init_alive,summary.operational_alive);
            assert(result.stage==fw::passed&&result.dma_disabled&&summary.init_alive&&summary.nvm_valid&&summary.calibrated);
            unsigned records=mode==17?8:4;
            assert(summary.records==records&&summary.replay_commands==records&&summary.operational_alive&&summary.replayed&&summary.regulatory_ready);
            assert(summary.scannable==36&&summary.active==(mode==5||mode==19?0u:20u));
            assert(summary.valid_mask==0x7fff&&summary.firmware_active_mask==0x7fff&&summary.nvm_active_mask==0x7fff);
            assert(summary.width20_mask==0&&summary.restricted_mask==(mode==19?0x7fffu:0x7800u));
            assert(io.replay_count==records&&checkpoint.nvm.address_from_factory&&checkpoint.nvm.optional_status==0x100);
            assert(summary.commands==io.host_commands+io.extra_commands);
        }else{
            if(result.stage!=fw::failed||!result.error)fprintf(stderr,"runtime failure model %u unexpectedly passed\n",mode);
            assert(result.stage==fw::failed&&result.error);
        }
        if(mode==1)assert(result.error==fw::calibration_timeout&&!io.regular);
        if(mode==2||mode==3)assert(result.error==fw::calibration_invalid&&!io.regular);
        if(mode==4)assert(result.error==fw::regulatory_invalid);
        if(mode==6)assert(result.error==fw::command_rejected);
        if(mode==8)assert(result.error==fw::alive_timeout&&summary.calibrated&&!summary.operational_alive);
        if(mode==9)assert(result.error==fw::radio_blocked&&!summary.operational_alive);
        if(mode==10)assert(result.error==fw::runtime_metadata&&!io.maps&&!pci.writes&&!result.dma_exposed);
        if(mode==12)assert(result.error==fw::radio_blocked&&!io.regular);
        if(mode>=14&&mode<=16)assert(result.error==fw::regulatory_invalid);
        if(mode==11||mode==13){assert(result.error==fw::stop_failed&&!result.dma_disabled);
            bool retained=false;for(auto value:memory)retained|=value!=0;assert(retained);}
        else if(mode!=10){assert(result.dma_disabled);for(auto value:memory)assert(!value);for(auto value:checkpoint.address)assert(!value);}
    }
    {
        std::vector<uint8_t> storage(rt::database_bytes);rt::Database db(storage.data());
        std::vector<uint8_t> record(12);nv::store16(record.data(),1);nv::store16(record.data()+2,8);
        assert(db.add(record.data(),record.size())&&db.records==1&&db.bytes==12);
        assert(db.add(record.data(),record.size())&&db.records==1&&db.bytes==12&&!db.complete());
        nv::store16(record.data(),4);nv::store16(record.data()+4,16);assert(!db.add(record.data(),record.size()));
        nv::store16(record.data()+4,0);nv::store16(record.data()+2,4000);assert(!db.add(record.data(),record.size()));
        assert(!db.add(nullptr,12)&&!db.add(record.data(),3));
    }
    {
        auto corrupt=data;unsigned at=find_tlv(corrupt,22);put(corrupt,at+8,1);
        fw::Image unused{};rt::Metadata rejected{};assert(!rt::parse(corrupt.data(),corrupt.size(),unused,rejected));
        corrupt=data;at=find_tlv(corrupt,48);put(corrupt,at+4,3);assert(!rt::parse(corrupt.data(),corrupt.size(),unused,rejected));
    }
    puts("PASS: pinned operational image/calibration metadata, INIT notification ordering and bounds, verified reset/handoff, calibration replay, regulatory channel intersection and cleanup");
}
