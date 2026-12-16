#include "iwl8265_fixture.h"

int main(int argc,char** argv){
    assert(argc==2);std::ifstream file(argv[1],std::ios::binary);assert(file);
    std::vector<uint8_t> real((std::istreambuf_iterator<char>(file)),{});fw::Image image{};
    assert(fw::parse(real.data(),real.size(),image)==fw::valid&&image.count==13&&image.cpu_split==5&&image.paging_split==10);
    assert(image.major==36&&image.minor==0xca7b901d&&image.phy==0x330018&&image.paging_bytes==0x27000);
    auto small=small_image();fw::Image sample{};assert(fw::parse(small.data(),small.size(),sample)==fw::valid);
    for(unsigned length=0;length<small.size();++length)assert(fw::parse(small.data(),length,sample)!=fw::valid);
    for(unsigned mode=0;mode<10;++mode){auto bytes=small;
        if(mode==0)bytes[4]^=1;if(mode==1)put(bytes,72,35);
        if(mode==2)tlv(bytes,27,words({2}));if(mode==3)put(bytes,92,0xffffffff);
        if(mode==4)put(bytes,find_tlv(bytes,27)+8,1);
        if(mode==5)put(bytes,find_tlv(bytes,20)+8,0xfffffff0);
        if(mode==6)put(bytes,find_tlv(bytes,20)+8,fw::cpu_separator);
        if(mode==7)put(bytes,find_tlv(bytes,36)+8,35);
        if(mode==8)put(bytes,find_tlv(bytes,32)+8,4097);
        if(mode==9)bytes.push_back(0);
        assert(fw::parse(bytes.data(),bytes.size(),sample)!=fw::valid);
    }
    uint32_t seed=0x826536;for(unsigned i=0;i<3000;++i){auto bytes=small;
        seed=seed*1664525+1013904223;unsigned at=seed%bytes.size();seed=seed*1664525+1013904223;bytes[at]^=(uint8_t)(seed|1);
        fw::parse(bytes.data(),bytes.size(),sample);
    }
    for(bool v4:{false,true}){fw::Alive alive{};auto bytes=alive_buffer(v4);assert(fw::notification(bytes.data(),bytes.size(),alive)==fw::alive_ok&&alive.lmac_major==36);
        bytes[8]=0xad;bytes[9]=0xde;assert(fw::notification(bytes.data(),bytes.size(),alive)==fw::alive_error);
        put(bytes,0,3);assert(fw::notification(bytes.data(),bytes.size(),alive)==fw::malformed);}
    for(unsigned i=0;i<3000;++i){auto bytes=alive_buffer();seed=seed*1664525+1013904223;put(bytes,0,seed);fw::Alive alive{};fw::notification(bytes.data(),bytes.size(),alive);}
    {
        struct WakePci:Pci {
            void w16(unsigned at,uint16_t value){
                if(at==0x44){assert(!(r16(4)&7)&&!(value&0x8003));words[at/2]=value;}
                else Pci::w16(at,value);
            }
            void w32(unsigned at,uint32_t value){assert(!(r16(4)&7)&&(at==0x10||at==0x14));seed32(at,value);}
        } pci;
        std::vector<uint8_t> memory(fw::dma_bytes);Io io(pci,image,memory,0x20000000);
        auto selected=device();pci.missing=true;
        assert(!fw::resume_pci(selected,pci,io)&&!pci.writes);
        pci.missing=false;pci.words[0x44/2]=0x8003;pci.seed32(0x10,4);
        assert(fw::resume_pci(selected,pci,io)&&io.slept_us>=10000&&!(pci.r16(4)&7));
        assert(pci.r32(0x10)==selected.bars[0]&&!(pci.r16(0x44)&3));
        pci.seed32(0x10,0xe0000004);
        assert(!fw::resume_pci(selected,pci,io)&&pci.r32(0x10)==0xe0000004);
        pci.reject_stop=pci.master_seen=true;
        assert(!fw::resume_pci(selected,pci,io));
    }
    for(unsigned mode=0;mode<14;++mode){Pci pci;std::vector<uint8_t> memory(fw::dma_bytes);uint64_t physical=mode==13?0x120000000ull:0x20000000ull;Io io(pci,image,memory,physical);
        if(mode==1)io.no_clock=true;if(mode==2)io.blocked=true;if(mode==3)io.bad_revision=true;
        if(mode==4)io.rx_busy=true;if(mode==5)io.dma_stall=true;if(mode==6)io.no_alive=true;
        if(mode==7)io.bad_alive=true;if(mode==8)io.reject_alive=true;if(mode==9)io.firmware_error=true;
        if(mode==10)io.disappear=true;if(mode==11)pci.reject_master=true;if(mode==12)pci.reject_stop=true;
        auto selected=device();fw::Bootstrap<Pci,Io> boot(pci,io,selected,image,memory.data(),physical);auto result=boot.run();
        assert(result.safe_to_retry()==(mode!=10&&mode!=12));
        if(!mode){fw::BootResult early{};early.error=fw::bad_pci;assert(early.safe_to_retry());
            early.error=fw::stop_failed;assert(!early.safe_to_retry());}
        if(mode==0||mode==13){assert(result.stage==fw::passed&&result.alive&&result.dma_exposed&&result.dma_disabled&&result.error==fw::boot_ok);
            assert(io.section_index==image.paging_split&&result.chunks==io.chunk_count&&result.chunks>9);}
        else{assert(result.stage==fw::failed&&result.error!=fw::boot_ok);
            if(mode!=10&&mode!=12)assert(result.dma_disabled&&!(pci.r16(4)&4));}
        if(mode==2||mode==3)assert(!io.resets&&!result.dma_exposed);
        if(mode==4)assert(result.error==fw::rx_stop_timeout&&!result.dma_exposed);
        if(mode==5)assert(result.error==fw::dma_timeout&&result.dma_exposed);
        if(mode==5)assert(result.last_stage==fw::cpu1&&io.slept_us>=999000);
        if(mode==6)assert(result.error==fw::alive_timeout);
        if(mode==6)assert(result.last_stage==fw::alive_wait&&io.slept_us>=2000000);
        if(mode==7)assert(result.error==fw::bad_notification);
        if(mode==8)assert(result.error==fw::alive_rejected);
        if(mode==9)assert(result.error==fw::firmware_fault);
        if(mode==12)assert(result.error==fw::stop_failed&&!result.dma_disabled);
    }
    {Pci pci;std::vector<uint8_t> memory(fw::dma_bytes);Io io(pci,image,memory,0x20000000);auto d=device();d.revision=0x78;
        fw::Bootstrap<Pci,Io> boot(pci,io,d,image,memory.data(),0x20000000);auto result=boot.run();assert(result.error==fw::bad_pci&&!pci.writes&&!io.maps);}
    puts("PASS: pinned real/synthetic firmware parsing, truncation/mutations, INIT chunk/CPU ordering, 36-bit DMA, RX ALIVE framing, failures/timeouts and DMA shutdown");
}
