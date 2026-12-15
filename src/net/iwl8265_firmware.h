#ifndef WYZAR_IWL8265_FIRMWARE_H
#define WYZAR_IWL8265_FIRMWARE_H
#include <stdint.h>
#include <stddef.h>
// Intel TLV container, API 36. Definitions checked against FreeBSD 14.2 iwm
// and Linux v6.12 iwlwifi/fw/file.h. No firmware instructions are interpreted.
namespace net::iwl8265::fw {
constexpr uint32_t cpu_separator=0xffffcccc,paging_separator=0xaaaabbbb;
constexpr unsigned max_sections=32,max_file=4*1024*1024;
inline uint16_t le16(const uint8_t* p){return (uint16_t)(p[0]|((uint16_t)p[1]<<8));}
inline uint32_t le32(const uint8_t* p){return le16(p)|((uint32_t)le16(p+2)<<16);}
struct Section {const uint8_t* data=nullptr;uint32_t address=0,size=0;};
struct Image {
    Section init[max_sections]{};unsigned count=0,cpu_split=0,paging_split=0;
    uint32_t major=0,minor=0,serial=0,phy=0,paging_bytes=0;
};
enum Error {valid,short_file,header,tlv_bounds,duplicate,metadata,section_bounds,section_order,missing};
inline bool section_range(uint32_t address,uint32_t size){
    if(!size||size>512*1024||address>0xffffffffu-size)return false;
    constexpr uint32_t ranges[][2]={{0,0x80000},{0x400000,0x468000},{0x800000,0x818000},
        {0x880000,0x888000},{0xc0080000,0xc0090000},{0xc0880000,0xc0888000},
        {0x80458000,0x80468000},{0x01000000,0x01100000}};
    for(const auto& range:ranges)if(address>=range[0]&&address<range[1]&&size<=range[1]-address)return true;
    return false;
}
inline Error parse(const uint8_t* bytes,size_t size,Image& image,unsigned section_kind=20){
    image={};
    if(!bytes||size<88||size>max_file)return short_file;
    if(section_kind!=19&&section_kind!=20)return metadata;
    if(le32(bytes)||le32(bytes+4)!=0x0a4c5749||le32(bytes+72)!=36)return header;
    bool cpus=false,phy=false,version=false,paging=false,split=false,page_split=false;
    unsigned count=0,tlvs=0;size_t at=88;
    while(at<size){
        if(++tlvs>4096||size-at<8)return tlv_bounds;
        uint32_t kind=le32(bytes+at),length=le32(bytes+at+4);at+=8;
        if(length>size-at)return tlv_bounds;
        const uint8_t* value=bytes+at;size_t padded=((size_t)length+3)&~(size_t)3;
        if(padded>size-at)return tlv_bounds;at+=padded;
        if(kind==27){if(cpus)return duplicate;cpus=true;if(length!=4||le32(value)!=2)return metadata;}
        else if(kind==23){if(phy)return duplicate;phy=true;if(length!=4)return metadata;image.phy=le32(value);}
        else if(kind==32){if(paging)return duplicate;paging=true;if(length!=4||le32(value)>1024*1024||(le32(value)&4095))return metadata;image.paging_bytes=le32(value);}
        else if(kind==36){
            if(version)return duplicate;version=true;if(length!=12||le32(value)!=36)return metadata;
            image.major=le32(value);image.minor=le32(value+4);image.serial=le32(value+8);
        }else if(kind==section_kind){
            if(length<4||count==max_sections)return section_bounds;
            uint32_t address=le32(value),payload=length-4;
            if(address==cpu_separator){
                if(split||page_split||!count||count>16||payload>64)return section_order;
                split=true;image.cpu_split=count;
            }else if(address==paging_separator){
                if(!split||page_split||count==image.cpu_split+1||count-image.cpu_split-1>16||payload>64)return section_order;
                page_split=true;image.paging_split=count;
            }else if(!section_range(address,payload))return section_bounds;
            image.init[count++]={value+4,address,payload};
        }
    }
    if(!cpus||!phy||!version||!paging||!image.paging_bytes||!split||!page_split||count!=image.paging_split+3)return missing;
    const auto& signature=image.init[image.paging_split+1];const auto& page=image.init[image.paging_split+2];
    if(signature.address!=0x440000||signature.size>4096||page.address!=0x1000000||page.size!=image.paging_bytes)return section_bounds;
    image.count=count;return valid;
}
struct Alive {uint16_t status=0,flags=0;uint32_t lmac_major=0,lmac_minor=0,umac_major=0,umac_minor=0,scheduler_base=0;};
// Validate a notification within one owned 4 KiB RX buffer, including the
// status word, command header, exact ALIVE v3/v4 payload and aligned walk.
enum Notification {ignored,alive_ok,alive_error,malformed};
inline Notification notification(const uint8_t* bytes,unsigned size,Alive& alive){
    if(!bytes||size>4096)return malformed;
    for(unsigned at=0;at+8<=size;){
        uint32_t status=le32(bytes+at);
        if(!status||status==0x55550000)return ignored;
        unsigned length=status&0x3fff;
        if(length<4||length>size-at-4)return malformed;
        if(bytes[at+4]==1&&bytes[at+5]==0){
            unsigned payload=length-4;if(payload!=68&&payload!=116)return malformed;
            const uint8_t* p=bytes+at+8;unsigned umac=payload==68?52:100;
            alive={le16(p),le16(p+2),le32(p+4),le32(p+8),le32(p+umac),le32(p+umac+4),le32(p+40)};
            return alive.status==0xcafe?alive_ok:alive_error;
        }
        unsigned advance=(length+4+63)&~63u;if(advance>size-at)return ignored;at+=advance;
    }return ignored;
}
}
#endif
