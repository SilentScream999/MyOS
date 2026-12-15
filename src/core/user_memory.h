#ifndef WYZAR_USER_MEMORY_RANGE_H
#define WYZAR_USER_MEMORY_RANGE_H
#include <stdint.h>
namespace user_memory {
static bool user_range(uint64_t address,uint64_t bytes,bool write){
    if(!address||!bytes||address>=USERSPACE_END||bytes>USERSPACE_END-address)return false;
    for(uint64_t page=address&~4095ull;page<address+bytes;page+=4096){
        uint64_t table=read_cr3()&PTE_ADDR_MASK;
        for(int shift=39;shift>=12;shift-=9){
            uint64_t entry=((volatile uint64_t*)(HHDM+table))[(page>>shift)&511];
            if((entry&5)!=5||(write&&!(entry&2)))return false;
            if(shift==12||((shift==30||shift==21)&&(entry&128)))break;table=entry&PTE_ADDR_MASK;
        }
    }return true;
}
}
#endif
