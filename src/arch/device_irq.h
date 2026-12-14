#ifndef WYZAR_DEVICE_IRQ_H
#define WYZAR_DEVICE_IRQ_H
#include "idt.h"
#include "pci_msi.h"
namespace device_irq {
static constexpr uint64_t apic_address=0xffff8d0000000000ull;
static volatile uint32_t* lapic=nullptr;static uint64_t mapped_physical=0;
static bool extended=false;static uint32_t destination=0;static unsigned allocated=0;
static uint64_t read_msr(unsigned reg){uint32_t low,high;asm volatile("rdmsr":"=a"(low),"=d"(high):"c"(reg));return ((uint64_t)high<<32)|low;}
static void write_msr(unsigned reg,uint64_t value){asm volatile("wrmsr"::"c"(reg),"a"((uint32_t)value),"d"((uint32_t)(value>>32)):"memory");}
static uint32_t read(unsigned reg){return extended?(uint32_t)read_msr(0x800+(reg>>4)):lapic[reg/4];}
static void eoi(){if(extended)write_msr(0x80b,0);else lapic[0xb0/4]=0;}
static bool prepare(){
    uint32_t a,b,c,d;asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    if(!(d&(1u<<9)))return false;
    uint64_t base=read_msr(0x1b);if(!(base&(1u<<11)))return false;
    extended=base&(1u<<10);
    if(!extended){uint64_t physical=base&0xffffff000ull;if(!physical)return false;
        if(physical!=mapped_physical){map_mmio_region(physical,apic_address,4096);mapped_physical=physical;lapic=(volatile uint32_t*)apic_address;}
    }
    // Use an already enabled LAPIC; do not take timer/firmware ownership here.
    if(!(read(0xf0)&0x100)||(read(0x80)&255))return false;
    destination=extended?read(0x20):read(0x20)>>24;
    if(destination>255)return false;g_device_irq_eoi=eoi;return true;
}
static unsigned allocate(irq_handler_t handler){
    if(!handler||allocated==DEVICE_IRQ_COUNT||!prepare())return 0;
    unsigned vector=DEVICE_IRQ_BASE+allocated++;g_device_irq_handlers[vector-DEVICE_IRQ_BASE]=handler;
    // Routes are never recycled: an in-flight MSI cannot target another driver.
    asm volatile("mfence":::"memory");return vector;
}
}
#endif
