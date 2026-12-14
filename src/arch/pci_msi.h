#ifndef WYZAR_PCI_MSI_H
#define WYZAR_PCI_MSI_H
#include <stdint.h>
// Single fixed, edge-triggered physical-destination MSI. Deliberately excludes
// interrupt remapping, MSI-X and APIC IDs above 255; callers retain polling.
namespace pci_msi {
template<class Config> unsigned find(Config& config){
    if(!(config.r16(6)&16))return 0;
    unsigned at=config.r32(0x34)&255;uint64_t seen=0;
    for(unsigned i=0;at&&i<48;++i){
        if(at<0x40||at>0xfc||(at&3))return 0;
        uint64_t bit=1ull<<((at-0x40)/4);if(seen&bit)return 0;seen|=bit;
        uint32_t cap=config.r32(at);if((cap&255)==5)return at;at=(cap>>8)&255;
    }return 0;
}
struct Route {
    unsigned capability=0,mask_offset=0;bool active=false;
    template<class Config> void disable(Config& config){
        if(!capability)return;
        uint16_t control=config.r16(capability+2);
        if(control!=0xffff){if(mask_offset)config.w32(mask_offset,0xffffffffu);config.w16(capability+2,control&~1u);}
        active=false;
    }
    template<class Config> bool enable(Config& config,unsigned cap,uint32_t destination,unsigned vector){
        if(destination>255||vector<48||vector>=255||cap<0x40||cap>0xf4||(cap&3))return false;
        if((config.r32(cap)&255)!=5)return false;
        uint16_t control=config.r16(cap+2);
        unsigned size=(control&128)?14:10;if(control&256)size+=10;
        if(control==0xffff||cap+size>256)return false;
        capability=cap;mask_offset=(control&256)?cap+((control&128)?16:12):0;
        disable(config);
        if(config.r16(cap+2)&1)return false; // Never rewrite a live MSI route.
        config.w32(cap+4,0xfee00000u|(destination<<12));
        if(control&128)config.w32(cap+8,0);
        unsigned data=cap+((control&128)?12:8);config.w16(data,(uint16_t)vector);
        // MME=0 selects exactly one message; keep read-only capabilities intact.
        config.w16(cap+2,(control&~0x71u)|1u);
        if(mask_offset)config.w32(mask_offset,0xfffffffeu);
        active=(config.r16(cap+2)&0x71)==1&&config.r32(cap+4)==(0xfee00000u|(destination<<12))&&config.r16(data)==vector;
        if(!active)disable(config);return active;
    }
};
}
#endif
