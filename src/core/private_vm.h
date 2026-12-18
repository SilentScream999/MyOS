#pragma once
#include "vm_abi.h"
#include "../arch/user_address_space.h"

// Dedicated PML4 slot. No other user task runs with this CR3. The caller
// serializes mutations, and the normal ownership walk reclaims all tables.
namespace private_vm {
constexpr uint64_t tag=1ull<<10, mask=0x000ffffffffff000ull;
constexpr unsigned pages=VM_BYTES/4096, tables=pages/512;
static_assert(VM_BASE%(1ull<<39)==0 && pages%512==0 && tables<=512);

template<class IO>
int64_t control(IO& io,uint64_t address,uint64_t size,uint64_t op){
    if(!size||size>VM_BYTES||address%4096||
       (op!=0&&op!=VM_READ&&op!=(VM_READ|VM_WRITE)&&op!=VM_RELEASE&&op!=VM_QUERY))
        return -22;
    if(address){
        if(address<VM_BASE||address-VM_BASE>VM_BYTES-size)return -22;
    }else if(op==VM_RELEASE||op==VM_QUERY)return -22;
    unsigned count=(size+4095)/4096;
    auto& root=io.root()[VM_BASE>>39];
    if(!root){
        if(address)return -12;
        // Build an unpublished subtree. Never descend into or replace an ELF
        // mapping, even if the loader populated only part of this slot.
        uint64_t frames[tables+2];
        for(unsigned i=0;i<tables+2;++i){
            if(!(frames[i]=io.take())){
                while(i)io.drop(frames[--i]);
                return -12;
            }
        }
        io.table(frames[0])[0]=frames[1]|7;
        for(unsigned i=0;i<tables;++i)io.table(frames[1])[i]=frames[i+2]|7;
        root=frames[0]|7|tag;
    }
    if((root&(tag|7))!=(tag|7))return -12;
    auto* pd=io.table(io.table(root&mask)[0]&mask);
    auto leaf=[&](unsigned i)->volatile uint64_t&{return io.table(pd[i/512]&mask)[i%512];};
    auto permissions=[&](uint64_t phys){
        // PROT_NONE keeps the frame present for teardown but supervisor-only.
        return phys | USER_PAGE_OWNED | (1ull<<63) | 1 | (op&VM_READ?4:0) | (op&VM_WRITE?2:0);
    };
    auto clear=[&](unsigned i){
        auto& pte=leaf(i);
        uint64_t phys=pte&mask;
        pte=0;
        io.flush(VM_BASE+4096ull*i);
        io.drop(phys);
    };
    if(!address){
        unsigned run=0,first=0;
        while(first+run<pages&&run<count){
            if(leaf(first+run)){first+=run+1;run=0;}
            else ++run;
        }
        if(run<count)return -12;
        for(unsigned i=0;i<count;++i){
            auto phys=io.take();
            if(!phys){
                while(i)clear(first+--i);
                return -12;
            }
            leaf(first+i)=permissions(phys);
            io.flush(VM_BASE+4096ull*(first+i));
            if(i%16==15)io.checkpoint();
        }
        return VM_BASE+4096ull*first;
    }
    unsigned start=(address-VM_BASE)/4096;
    // Validate the entire interval before changing any permission or ownership.
    for(unsigned i=start;i<start+count;++i)
        if((leaf(i)&(USER_PAGE_OWNED|1))!=(USER_PAGE_OWNED|1))return -12;
    if(op==VM_QUERY){
        uint64_t entry=leaf(start);
        return entry&4?(entry&2?3:1):0;
    }
    for(unsigned i=start;i<start+count;++i){
        if(op==VM_RELEASE)clear(i);
        else{
            leaf(i)=permissions(leaf(i)&mask);
            io.flush(VM_BASE+4096ull*i);
        }
        if(i%16==15)io.checkpoint();
    }
    return 0;
}
}
