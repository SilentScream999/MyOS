#ifndef WYZAR_PCI_CONFIG_ACCESS_H
#define WYZAR_PCI_CONFIG_ACCESS_H
#include "../core/helpers.h"
struct PciConfigAccess {
    uint64_t base=0;uint8_t first=0,bus=0,slot=0,function=0;
    uint16_t r16(unsigned reg){return pci_cfg_read16(base,first,bus,slot,function,(uint16_t)reg);}
    uint32_t r32(unsigned reg){return pci_cfg_read32(base,first,bus,slot,function,(uint16_t)reg);}
    void w16(unsigned reg,uint16_t value){pci_cfg_write16(base,first,bus,slot,function,(uint16_t)reg,value);}
    void w32(unsigned reg,uint32_t value){pci_cfg_write32(base,first,bus,slot,function,(uint16_t)reg,value);}
};
#endif
