#pragma once
#include <stdint.h>

// ACPI TPM2 common header, revisions 3 and 4+. No MMIO or TPM commands.
namespace tpm_inventory {
enum Interface { absent, invalid, acpi, fifo, crb, crb_acpi, other };
inline Interface inspect(const uint8_t* p,unsigned bytes){
    if(!p)return absent;
    if(bytes<52||bytes>4096||p[0]!='T'||p[1]!='P'||p[2]!='M'||p[3]!='2'||p[8]<3)return invalid;
    auto word=[&](unsigned i){
        return unsigned(p[i])|(unsigned(p[i+1])<<8)|(unsigned(p[i+2])<<16)|(unsigned(p[i+3])<<24);
    };
    if(word(4)!=bytes)return invalid;
    unsigned sum=0;
    for(unsigned i=0;i<bytes;++i)sum+=p[i];
    if(sum&255)return invalid;
    switch(word(48)){
        case 2:return acpi;
        case 6:return fifo;
        case 7:return crb;
        case 8:return crb_acpi;
        default:return other;
    }
}
inline const char* name(Interface type){
    switch(type){
        case absent:return "no TPM2 table";
        case invalid:return "invalid TPM2 table";
        case acpi:return "ACPI";
        case fifo:return "FIFO";
        case crb:return "CRB";
        case crb_acpi:return "CRB with ACPI";
        default:return "other start method";
    }
}
}
