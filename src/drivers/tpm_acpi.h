#pragma once
#include "../arch/tpm_resources.h"

// ACPI start method 2, MSFT0101. Only accept firmware-declared windows.
namespace tpm_acpi {
struct Device : Resources {
    uacpi_namespace_node* node=nullptr;
    bool allowed(uint64_t p,unsigned n){
        if(!memmap_req.response||p<0x100000||p>=0x100000000ULL||n>0x100000000ULL-p)return false;
        for(unsigned i=0;i<memmap_req.response->entry_count;++i){
            const auto& e=*memmap_req.response->entries[i];
            if(p<e.base+e.length&&e.base<p+n&&e.type!=LIMINE_MEMMAP_RESERVED&&e.type!=LIMINE_MEMMAP_ACPI_NVS)return false;
        }
        for(unsigned i=0;i<count;++i)if(ranges[i].contains(p,n))return true;
        return false;
    }
    void* map(uint64_t p,unsigned n){
        auto* ptr=uacpi_kernel_map(p,n);
        return ptr==UACPI_MAP_FAILED?nullptr:ptr;
    }
    bool invoke(unsigned fn){
        uint8_t guid[]={0xab,0x6c,0xbf,0x6b,0x63,0x54,0x14,0x47,0xb7,0xcd,0xf0,0x20,0x3c,3,0x68,0xd4};
        uacpi_data_view view{};view.bytes=guid;view.length=sizeof(guid);
        uacpi_object* objects[]={uacpi_object_create_buffer(view),uacpi_object_create_integer(1),
            uacpi_object_create_integer(fn),uacpi_object_create_package({nullptr,0})};
        uacpi_object_array args{objects,4};
        bool ok=false;
        if(objects[0]&&objects[1]&&objects[2]&&objects[3]){
            if(fn==0){
                uacpi_object* mask=nullptr;
                if(uacpi_eval_buffer(node,"_DSM",&args,&mask)==UACPI_STATUS_OK){
                    uacpi_data_view bits{};
                    ok=uacpi_object_get_buffer(mask,&bits)==UACPI_STATUS_OK&&bits.length&&(bits.bytes[0]&3)==3;
                    uacpi_object_unref(mask);
                }
            }else{
                uacpi_u64 result=1;
                ok=uacpi_eval_integer(node,"_DSM",&args,&result)==UACPI_STATUS_OK&&!result;
            }
        }
        for(auto* obj:objects)if(obj)uacpi_object_unref(obj);
        return ok;
    }
    bool start(volatile uint32_t* regs){
        regs[3]=1;
        asm volatile("mfence":::"memory");
        return invoke(1);
    }
    bool wait(volatile uint32_t* regs){
        uint64_t begin=_usb_rdtsc();
        while(regs[3]&1){
            if(_usb_rdtsc()-begin>tsc_hz)return false;
            asm volatile("pause");
        }
        return true;
    }
};
static uacpi_iteration_decision collect(void* ctx,uacpi_resource* r){
    static_cast<Device*>(ctx)->collect(*r);
    return UACPI_ITERATION_DECISION_CONTINUE;
}
static uacpi_iteration_decision discover(void* ctx,uacpi_namespace_node* node,uacpi_u32){
    auto& dev=*(Device*)ctx;
    dev.node=node;
    return UACPI_ITERATION_DECISION_BREAK;
}
static const char* probe(const uint8_t* table){
    if(!battery_acpi::ready||!tsc_hz)return "ACPI unavailable";
    battery_acpi::EcOwnership ownership;
    Device dev;
    uacpi_find_devices("MSFT0101",discover,&dev);
    if(!dev.node)return "MSFT0101 unavailable";
    auto status=uacpi_for_each_device_resource(dev.node,"_CRS",collect,&dev);
    if(auto* reason=dev.problem(status))return reason;
    if(!dev.invoke(0))return "ACPI start not advertised";
    uint64_t base=0;
    for(unsigned i=0;i<8;++i)base|=uint64_t(table[40+i])<<(i*8);
    return tpm_capability::query(dev,base);
}
}
