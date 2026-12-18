#pragma once
#include <uacpi/resources.h>
#include "tpm_capability.h"

namespace tpm_acpi {
struct Resources {
    tpm_capability::Region ranges[8]{};
    unsigned count=0;
    bool readonly=false,unsupported=false,empty=false,overflow=false;

    void add(uint64_t start,uint64_t length,unsigned access){
        if(!start||!length||start>=0x100000000ULL||length>0x100000000ULL-start){
            empty=true;
            return;
        }
        if(access!=UACPI_WRITABLE){readonly=true;return;}
        if(count==8){overflow=true;return;}
        ranges[count++]={start,length};
    }
    template<class Address> void address(const Address& m){
        const auto& c=m.common;
        if(c.type!=UACPI_RANGE_MEMORY)return;
        // Only consume fully resolved, untranslated system memory. The upper
        // bound here is the last byte, unlike the Memory32 maximum base.
        if(c.direction!=UACPI_CONSUMER||c.decode_type!=UACPI_POSITIVE_DECODE||
           !c.fixed_min_address||!c.fixed_max_address||m.translation_offset||
           c.attribute.memory.translation!=UACPI_IO_MEM_STATIC||m.granularity||
           !m.address_length||m.maximum<m.minimum||m.maximum-m.minimum!=m.address_length-1){
            unsupported=true;
            return;
        }
        add(m.minimum,m.address_length,c.attribute.memory.write_status);
    }
    void collect(const uacpi_resource& r){
        switch(r.type){
        case UACPI_RESOURCE_TYPE_FIXED_MEMORY32:
            add(r.fixed_memory32.address,r.fixed_memory32.length,r.fixed_memory32.write_status);
            break;
        case UACPI_RESOURCE_TYPE_MEMORY32:
            if(r.memory32.minimum!=r.memory32.maximum){unsupported=true;break;}
            add(r.memory32.minimum,r.memory32.length,r.memory32.write_status);
            break;
        case UACPI_RESOURCE_TYPE_ADDRESS32:address(r.address32);break;
        case UACPI_RESOURCE_TYPE_ADDRESS64:address(r.address64);break;
        case UACPI_RESOURCE_TYPE_ADDRESS64_EXTENDED:address(r.address64_extended);break;
        case UACPI_RESOURCE_TYPE_MEMORY24:
        case UACPI_RESOURCE_TYPE_ADDRESS16:unsupported=true;break;
        default:break;
        }
    }
    const char* problem(uacpi_status status)const{
        if(status==UACPI_STATUS_NOT_FOUND)return "_CRS unavailable";
        if(status!=UACPI_STATUS_OK)return "_CRS evaluation or decoding failed";
        if(overflow)return "too many TPM memory ranges";
        if(count)return nullptr;
        if(readonly)return "_CRS read-only, PCRs unchecked. Use UEFI TPM probe";
        if(unsupported)return "_CRS unsupported memory descriptor";
        if(empty)return "_CRS empty or out-of-range memory";
        return "_CRS lists no memory ranges";
    }
};
}
