#pragma once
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
            const auto& image=*current_image;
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
