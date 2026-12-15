#include "iwl8265_fixture.h"
#include "src/net/iwl8265_nvm.h"
namespace nv=fw::nvm;
struct NvmIo:Io {
    std::array<std::vector<uint8_t>,13> sections;
    unsigned produced=1,host_commands=0,nvm_reads=0;bool scheduler_ready=false;
    bool bad_scheduler=false,no_reply=false,wrong_sequence=false,wrong_queue=false,rejected=false;
    bool bad_offset=false,bad_type=false,bad_length=false,bad_status=false,huge_reply=false,bad_mac=false,legacy_paging=false,empty_error_header=false;
    unsigned padding=0,type_bits=0;bool fixed_reply=false;int truncated_header=-1;
    unsigned error_section=13,error_status=0x100,error_length=2048,error_after=0;
    bool stale_eof=false,drop_optional_reply=false;int short_error_header=-1;
    NvmIo(Pci& pci,const fw::Image& image,std::vector<uint8_t>& bytes,uint64_t address):Io(pci,image,bytes,address){
        sections[1].resize(12);put(sections[1],0,0xe50);put(sections[1],6,1);
        sections[3].resize(2600);for(unsigned i=0;i<51;++i){sections[3][i*2]=1;}
        sections[3][0x507*2]=7;
        sections[12]=words({0x33000000,15});
        sections[11]={0,0,2,0x11,0x22,0x33,0x44,0x55}; // Synthetic locally administered address.
        sections[10].resize(16,0xa5);
    }
    uint32_t read(unsigned at){
        if(at==0x450){
            if(prph_address==0xa02c00)return bad_scheduler?0:0x800000;
            if(prph_address==0xa03080)return bad_mac?0:0x02112233;
            if(prph_address==0xa03084)return bad_mac?0:0x00004455;
        }
        return Io::read(at);
    }
    void write(unsigned at,uint32_t value){
        if(at==0x44c&&prph_address==0xa02e54&&value==(1u<<9))scheduler_ready=true;
        Io::write(at,value);
        if(at==0x1af0&&value==0xffffffff&&!no_alive)put(memory,fw::rx_buffers+8+40,0x800000);
        if(at!=0x460||!(value&255))return;
        assert(scheduler_ready&&((value>>8)&255)==9);++host_commands;
        unsigned index=((value&255)+255)&255;const uint8_t* command=memory.data()+nv::command_buffer;
        unsigned code=command[0],group=command[1],header=group?8:4;
        assert(command[2]==index&&command[3]==9&&(code==0x4f||code==0x88));
        const uint8_t* descriptor=memory.data()+fw::tx_descriptors+9*fw::tx_ring_bytes+index*128;
        uint64_t address=fw::le32(descriptor+4)|((uint64_t)(fw::le16(descriptor+8)&15)<<32);
        unsigned wire_length=fw::le16(descriptor+8)>>4;
        assert(descriptor[3]==1&&address==physical+nv::command_buffer);
        std::vector<uint8_t> payload;
        if(code==0x4f){
            assert(group==1&&wire_length==152&&fw::le16(command+4)==144);
            const uint8_t* request=command+8;
            unsigned blocks=(image.paging_bytes+32767)/32768,pages=image.paging_bytes/4096;
            assert(fw::le32(request)==(0x300|(pages-(blocks-1)*8))&&fw::le32(request+4)==15&&fw::le32(request+8)==blocks);
            assert(((uint64_t)fw::le32(request+12)<<12)==physical+fw::dma_bytes);
            const auto& signature=image.init[image.paging_split+1];const auto& data=image.init[image.paging_split+2];
            assert(!memcmp(memory.data()+fw::dma_bytes,signature.data,signature.size));
            for(unsigned i=signature.size;i<4096;++i)assert(!memory[fw::dma_bytes+i]);
            assert(!memcmp(memory.data()+fw::dma_bytes+4096,data.data,data.size));
            for(unsigned i=data.size;i<blocks*32768;++i)assert(!memory[fw::dma_bytes+4096+i]);
            for(unsigned i=0;i<blocks;++i)assert(((uint64_t)fw::le32(request+16+i*4)<<12)==physical+fw::dma_bytes+4096+i*32768);
        }else{
            ++nvm_reads;assert(group==0&&wire_length==12&&command[4]==0&&command[5]==0);
            unsigned section=fw::le16(command+6),offset=fw::le16(command+8),requested=fw::le16(command+10);
            assert(section<13&&requested==2048);auto& bytes=sections[section];
            unsigned length=offset<bytes.size()?(unsigned)bytes.size()-offset:0;if(length>requested)length=requested;
            payload.resize(8+length);nv::store16(payload.data(),offset+(bad_offset?1:0));
            nv::store16(payload.data()+2,length+(bad_length?1:0));nv::store16(payload.data()+4,(section+(bad_type?1:0))|type_bits);
            nv::store16(payload.data()+6,bad_status?42:length?0:1);
            if(!length&&empty_error_header){nv::store16(payload.data(),0);nv::store16(payload.data()+4,0);}
            if(length)memcpy(payload.data()+8,bytes.data()+offset,length);
            if(!length&&stale_eof)nv::store16(payload.data()+2,requested);
            // Nonzero ignored bytes prove padding never enters section data.
            unsigned padded=payload.size()+padding;if(padded>2056)padded=2056;
            payload.resize(fixed_reply?2056:padded,0xd7);
            if(truncated_header>=0)payload.resize(truncated_header);
            if(huge_reply){payload.resize(2057);nv::store16(payload.data()+2,2049);}
            if(section==error_section&&offset>=error_after){
                payload.resize(8);nv::store16(payload.data()+2,error_length);nv::store16(payload.data()+6,error_status);
                if(short_error_header>=0)payload.resize(short_error_header);
            }
        }
        if(no_reply||(drop_optional_reply&&code==0x88&&fw::le16(command+6)==11))return;
        unsigned slot=fw::rx_buffers+produced*4096;
        for(unsigned i=0;i<4096;++i)memory[slot+i]=0;
        put(memory,slot,payload.size()+4);memory[slot+4]=code;memory[slot+5]=(code==0x4f&&legacy_paging?0:group)|(rejected?0x40:0);
        memory[slot+6]=index+(wrong_sequence?1:0);memory[slot+7]=wrong_queue?0x89:9;
        if(!payload.empty())memcpy(memory.data()+slot+8,payload.data(),payload.size());
        produced=(produced+1)&255;nv::store16(memory.data()+fw::rx_status,produced);
    }
};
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
