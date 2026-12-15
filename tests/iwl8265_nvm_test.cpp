#include "iwl8265_nvm_fixture.h"
int main(int argc,char** argv){
    assert(argc==2);std::ifstream file(argv[1],std::ios::binary);assert(file);
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)),{});fw::Image image{};
    assert(fw::parse(data.data(),data.size(),image)==fw::valid);
    for(unsigned mode=0;mode<50;++mode){
        Pci pci;unsigned capacity=nv::allocation_bytes(image);std::vector<uint8_t> memory(capacity,0xa5);
        uint64_t physical=mode==19?0x120000000ull:0x20000000ull;NvmIo io(pci,image,memory,physical);auto selected=device();
        if(mode==1)io.sections[11].clear();
        if(mode==2)io.sections[11][2]=1;
        if(mode==3)io.bad_scheduler=true;
        if(mode==4)io.no_reply=true;
        if(mode==5)io.wrong_sequence=true;
        if(mode==6)io.wrong_queue=true;
        if(mode==7)io.rejected=true;
        if(mode==8)io.bad_offset=true;
        if(mode==9)io.bad_type=true;
        if(mode==10)io.bad_length=true;
        if(mode==11)io.bad_status=true;
        if(mode==12)io.huge_reply=true;
        if(mode==13)io.sections[1].resize(8193);
        if(mode==14){io.sections[11].clear();io.bad_mac=true;}
        if(mode==15)io.sections[3].resize(100);
        if(mode==16)pci.reject_stop=true;
        if(mode==17)put(io.sections[12],0,0);
        if(mode==18){for(unsigned sid:{1u,3u,12u,11u})io.sections[sid].resize(8192);io.sections[11][2]=1;}
        if(mode==20)io.legacy_paging=true;
        if(mode==21){io.empty_error_header=true;io.sections[11].clear();io.sections[1].resize(2048);}
        if(mode>=22&&mode<=24)io.padding=mode-21;
        if(mode==25){io.fixed_reply=true;io.empty_error_header=true;io.sections[11].clear();io.sections[1].resize(2048);}
        if(mode>=26&&mode<34)io.truncated_header=mode-26;
        // Synthetic upper-byte and arbitrary type values must not select the
        // bank or reject a reply matched by queue/index/opcode and offset.
        if(mode==34){io.type_bits=0xa700;io.sections[1].resize(64);}
        if(mode==35)io.type_bits=0xff00;
        if(mode==36)io.type_bits=0xffff;
        if(mode>=37)io.error_section=11;
        if(mode==38){io.error_status=42;io.error_length=65535;}
        if(mode==39)io.error_section=1;
        if(mode==40)io.error_status=0;
        if(mode==41){io.stale_eof=true;io.sections[1].resize(2048);}
        if(mode==42)io.short_error_header=7;
        if(mode==43){io.error_section=1;io.error_status=1;}
        if(mode==44){io.sections[11].resize(2048);io.error_after=2048;}
        if(mode==45)io.sections[10].clear();
        if(mode==46)io.bad_mac=true;
        if(mode==47){
            io.sections[1].resize(64);put(io.sections[1],0,0xe20);
            io.sections[3].resize(2560);io.sections[3][0x4c7*2]=7;io.sections[12].resize(32);
        }
        if(mode==48){io.error_status=0;io.error_length=2049;}
        if(mode==49)io.drop_optional_reply=true;
        nv::Readout<Pci,NvmIo> readout(pci,io,selected,image,memory.data(),physical,capacity);
        auto result=readout.run();auto summary=readout.summary;
        if(mode==0||mode==1||mode==2||mode==9||mode==19||mode==20||mode==21||(mode>=22&&mode<=25)||
           (mode>=34&&mode<=38)||mode==41||mode==47){
            assert(result.stage==fw::passed&&result.alive&&result.dma_disabled&&summary.paging_ready&&summary.configuration_valid&&summary.address_valid);
            assert(summary.valid_records==51&&summary.band24&&summary.band5&&summary.lar&&summary.tx_antennas==3&&summary.rx_antennas==3);
            assert(summary.commands==io.host_commands&&summary.sections>=4&&summary.bytes>2048);
            if(mode>=22&&mode<=24)assert(summary.bytes==2628&&summary.version==0xe50);
            if(mode==9||(mode>=34&&mode<=36)){
                assert(summary.bytes==(mode==34?2680u:2628u)&&summary.version==0xe50);
                assert(readout.section_lengths[0]==(mode==34?64u:12u)&&readout.section_lengths[1]==2600);
                assert(summary.reply_section==((11u+(mode==9?1u:0u))|io.type_bits));
            }
            if(mode==37||mode==38||mode==41||mode==47){
                assert(summary.address_from_factory&&summary.optional_status==io.error_status&&readout.section_lengths[3]==0);
                assert(readout.section_lengths[4]==16&&summary.sections==4);
                assert(summary.bytes==(mode==41?4672u:mode==47?2672u:2636u));
            }
            assert(!summary.reply_error);
        }else assert(result.stage==fw::failed&&result.error!=fw::boot_ok);
        if(mode==3)assert(result.error==fw::scheduler_invalid&&!io.host_commands);
        if(mode==4||mode==5||mode==6)assert(result.error==fw::command_timeout);
        if(mode==7)assert(result.error==fw::command_rejected);
        if(mode==8||mode==10||mode==11)assert(result.error==fw::nvm_reply);
        if(mode==8)assert(summary.reply_error==5&&summary.reply_offset==1);
        if(mode==10)assert(summary.reply_error==3&&summary.reply_bytes==20&&summary.data_bytes==13);
        if(mode==11)assert(summary.last_status==42);
        if(mode>=26&&mode<34)assert(result.error==fw::nvm_reply&&summary.reply_error==1&&summary.reply_bytes==mode-26);
        if(mode==12)assert(result.error==fw::bad_notification);
        if(mode==13||mode==18)assert(result.error==fw::nvm_limit);
        if(mode==14||mode==15||mode==17)assert(result.error==fw::nvm_invalid);
        if(mode==39||mode==44)assert(result.error==fw::nvm_reply&&summary.reply_error==4&&summary.last_status==0x100);
        if(mode==39)assert(!summary.sections&&!summary.optional_status);
        if(mode==40)assert(result.error==fw::nvm_reply&&summary.reply_error==3&&!summary.optional_status);
        if(mode==42)assert(result.error==fw::nvm_reply&&summary.reply_error==1&&!summary.optional_status);
        if(mode==43||mode==45||mode==46)assert(result.error==fw::nvm_invalid&&!summary.address_valid);
        if(mode==48)assert(result.error==fw::nvm_reply&&summary.reply_error==2&&!summary.optional_status);
        if(mode==49)assert(result.error==fw::command_timeout&&!summary.optional_status);
        if(mode==16)assert(result.error==fw::stop_failed&&!result.dma_disabled);
        else{assert(result.dma_disabled);for(auto byte:memory)assert(!byte);}
    }
    {Pci pci;std::vector<uint8_t> memory(nv::allocation_bytes(image));NvmIo io(pci,image,memory,0x20000000);auto selected=device();
        nv::Readout<Pci,NvmIo> readout(pci,io,selected,image,memory.data(),0x20000000,fw::dma_bytes);
        auto result=readout.run();assert(result.error==fw::bad_dma&&!pci.writes&&!io.maps);}
    {Pci pci;std::vector<uint8_t> memory(nv::allocation_bytes(image));NvmIo io(pci,image,memory,0x20000000);auto selected=device();
        nv::Readout<Pci,NvmIo> readout(pci,io,selected,image,memory.data(),0x20000000,memory.size());
        uint8_t write_request[8]={1};assert(!readout.command(0x88,0,write_request,sizeof(write_request))&&!io.writes);
        assert(!readout.command(0x4f,1,nullptr,144)&&!io.writes);}
    puts("PASS: paging/command DMA, sequence and reply validation, bounded padded/truncated NVM replies, header-only diagnostics, metadata/MAC fallback, timeout/error cleanup and private DMA buffer clearing");
}
