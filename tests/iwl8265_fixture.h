#pragma once
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
#include "src/net/iwl8265_boot.h"
using namespace net::iwl8265;
namespace fw=net::iwl8265::fw;
static void put(std::vector<uint8_t>& bytes,unsigned at,uint32_t value){assert(at+4<=bytes.size());for(unsigned i=0;i<4;++i)bytes[at+i]=value>>(i*8);}
static void append32(std::vector<uint8_t>& bytes,uint32_t value){unsigned at=bytes.size();bytes.resize(at+4);put(bytes,at,value);}
static void tlv(std::vector<uint8_t>& bytes,unsigned kind,const std::vector<uint8_t>& value){
    append32(bytes,kind);append32(bytes,value.size());bytes.insert(bytes.end(),value.begin(),value.end());while(bytes.size()&3)bytes.push_back(0);
}
static std::vector<uint8_t> words(std::initializer_list<uint32_t> values){std::vector<uint8_t> bytes;for(auto value:values)append32(bytes,value);return bytes;}
static std::vector<uint8_t> small_image(){
    std::vector<uint8_t> bytes(88);put(bytes,4,0x0a4c5749);put(bytes,72,36);
    tlv(bytes,27,words({2}));tlv(bytes,23,words({0x330018}));tlv(bytes,36,words({36,0xca7b901d,0}));tlv(bytes,32,words({4096}));
    tlv(bytes,20,words({0,0x12345678}));tlv(bytes,20,words({fw::cpu_separator}));
    tlv(bytes,20,words({0xc0080000,0x98765432}));tlv(bytes,20,words({fw::paging_separator}));
    tlv(bytes,20,words({0x440000,1}));auto page=words({0x1000000});page.resize(4100);tlv(bytes,20,page);return bytes;
}
static unsigned find_tlv(const std::vector<uint8_t>& bytes,unsigned kind){
    for(unsigned at=88;at<bytes.size();at+=8+((fw::le32(bytes.data()+at+4)+3)&~3u))if(fw::le32(bytes.data()+at)==kind)return at;
    assert(false);return 0;
}
static std::vector<uint8_t> alive_buffer(bool v4=false,unsigned status=0xcafe){
    std::vector<uint8_t> bytes(4096);unsigned payload=v4?116:68;put(bytes,0,payload+4);bytes[4]=1;
    bytes[8]=status;bytes[9]=status>>8;put(bytes,12,36);put(bytes,16,0xca7b901d);put(bytes,8+(v4?100:52),36);return bytes;
}
struct Pci {
    std::array<uint16_t,128> words{};unsigned writes=0;bool missing=false,reject_master=false,reject_stop=false;
    uint16_t r16(unsigned at){assert(!(at&1)&&at<256);return missing?0xffff:words[at/2];}
    uint32_t r32(unsigned at){assert(!(at&3)&&at<256);return r16(at)|((uint32_t)r16(at+2)<<16);}
    void w16(unsigned at,uint16_t value){assert(at==4||at==0x52||at==0x62);++writes;
        if(at==4&&reject_master&&(value&4))value&=~4u;
        if(at==4&&reject_stop&&!(value&4)&&master_seen)value|=4;
        words[at/2]=value;if(at==4&&(value&4))master_seen=true;}
    bool master_seen=false;
    void seed32(unsigned at,uint32_t value){words[at/2]=value;words[at/2+1]=value>>16;}
    Pci(){seed32(0,0x24fd8086);seed32(8,0x02800088);seed32(0x2c,0x11308086);seed32(0x10,0xf2000004);
        words[2]=6;words[0x52/2]=0x81;words[0x62/2]=0x8000;}
};
static NetworkDevice device(){NetworkDevice d{};d.vendor_id=0x8086;d.device_id=0x24fd;d.subsystem_vendor=0x8086;
    d.subsystem_device=0x1130;d.revision=0x88;d.base_class=2;d.subclass=0x80;d.bars[0]=0xf2000004;
    d.pm_cap=0x40;d.msi_cap=0x50;d.msix_cap=0x60;d.pcie_cap=0x70;return d;}
struct Io {
    Pci& pci;const fw::Image& image;const fw::Image* current_image;std::vector<uint8_t>& memory;uint64_t physical,clock=0;
    std::array<uint32_t,2048> registers{};unsigned maps=0,writes=0,resets=0,prph_address=0;uint64_t clock_limit=12000000;
    unsigned section_index=0,section_offset=0,chunk_count=0;uint32_t extended=0;
    bool no_clock=false,blocked=false,bad_revision=false,rx_busy=false,dma_stall=false,no_alive=false;
    bool bad_alive=false,reject_alive=false,firmware_error=false,disappear=false,unavailable=false;
    explicit Io(Pci& p,const fw::Image& fw,std::vector<uint8_t>& bytes,uint64_t address):pci(p),image(fw),current_image(&fw),memory(bytes),physical(address){
        registers[hw_rev/4]=0x230;registers[gp/4]=radio_enabled;registers[0x1c44/4]=0x1000000;
    }
    uint64_t now_us(){return clock;}
    uint64_t slept_us=0;
    void sleep_tick(){clock+=1000;slept_us+=1000;assert(clock<=clock_limit);}
    void delay_us(unsigned usec){clock+=usec;assert(clock<=clock_limit);}
    bool map(uint64_t address){++maps;assert(address==0xf2000000);return true;}
    uint32_t read(unsigned at){assert(!(at&3)&&at<8192);if(unavailable||pci.missing)return 0xffffffff;
        if(at==hw_rev&&bad_revision)return 0x240;
        if(at==gp){uint32_t value=registers[at/4];if(value&init_done){if(!no_clock)value|=clock_ready;}
            if(blocked)value&=~radio_enabled;return value;}
        if(at==0x1c44&&rx_busy)return 0;
        if(at==0x450){if(prph_address==0xa200b0)return 0x03000000;if(prph_address==0xa01ff8)return extended;return 0;}
        return registers[at/4];
    }
    void write(unsigned at,uint32_t value){assert(!(at&3)&&at<8192);++writes;
        if(at==8||at==0x10){registers[at/4]&=~value;return;}
        if(at==0x444||at==0x448){prph_address=(value&0xfffff)|0xa00000;return;}
        if(at==0x44c){if(prph_address==0xa01ff8)extended=value;return;}
        registers[at/4]=value;
        if(at==reset&&value==0x80){++resets;registers[gp/4]=radio_enabled;registers[8/4]=registers[0x10/4]=registers[0x1af0/4]=0;}
        if(at==0x1c00&&(value&0x80000000)){
            assert(pci.r16(4)&4);assert(registers[0x1bc4/4]==(physical+fw::rx_descriptors)>>8);
            assert(registers[0x1bc0/4]==(physical+fw::rx_status)>>4);
            for(unsigned i=0;i<fw::rx_count;++i)assert(fw::le32(memory.data()+fw::rx_descriptors+i*4)==(physical+fw::rx_buffers+i*4096)>>8);
        }
        if(at==0x1e20&&value==0x80100000){
            assert(pci.r16(4)&4);assert(!(pci.r16(0x52)&1)&&!(pci.r16(0x62)&0x8000));
            unsigned length=registers[0x194c/4]&0xfffff;
            uint64_t source=registers[0x1948/4]|((uint64_t)(registers[0x194c/4]>>28)<<32);assert(source==physical);
            if(section_index==current_image->cpu_split)++section_index;
            assert(section_index<current_image->paging_split);const auto& section=current_image->init[section_index];
            unsigned expected=section.size-section_offset;if(expected>fw::chunk_bytes)expected=fw::chunk_bytes;
            assert(length==expected&&registers[0x19c8/4]==section.address+section_offset);
            bool is_extended=registers[0x19c8/4]>=0x40000&&registers[0x19c8/4]<=0x57fff;assert(bool(extended&1)==is_extended);
            assert(!memcmp(memory.data(),section.data+section_offset,length));
            section_offset+=length;if(section_offset==section.size){section_offset=0;++section_index;}++chunk_count;
            if(disappear){pci.missing=true;return;}
            if(firmware_error){registers[8/4]|=1u<<25;return;}
            if(!dma_stall){registers[8/4]|=1u<<27;registers[0x10/4]|=1;}
        }
        if(at==0x1af0&&value==0xffffffff&&!no_alive){
            auto bytes=alive_buffer(false,reject_alive?0xdead:0xcafe);
            if(bad_alive)put(bytes,0,4096);
            memcpy(memory.data()+fw::rx_buffers,bytes.data(),bytes.size());memory[fw::rx_status]=1;
        }
    }
    void publish(){}void acquire(){}
};
