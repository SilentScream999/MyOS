#ifndef WYZAR_RTL8168_DRIVER_H
#define WYZAR_RTL8168_DRIVER_H
#include "../net/rtl8168.h"
#include "pci_config.h"

namespace rtl8168_driver {
static constexpr uint64_t mmio_base=0xffff8c0000000000ull;
struct Access {
    uint64_t mmio=0,cycles_per_us=3000;
    uint8_t r8(unsigned reg)const{return *(volatile uint8_t*)(mmio+reg);}
    uint16_t r16(unsigned reg)const{return *(volatile uint16_t*)(mmio+reg);}
    uint32_t r32(unsigned reg)const{return *(volatile uint32_t*)(mmio+reg);}
    void w8(unsigned reg,uint8_t value){*(volatile uint8_t*)(mmio+reg)=value;}
    void w16(unsigned reg,uint16_t value){*(volatile uint16_t*)(mmio+reg)=value;}
    void w32(unsigned reg,uint32_t value){*(volatile uint32_t*)(mmio+reg)=value;}
    void publish(){__asm__ volatile("mfence":::"memory");}
    void acquire(){__asm__ volatile("lfence":::"memory");}
    void delay_us(unsigned us){
        uint64_t start=_usb_rdtsc(),ticks=cycles_per_us*us;
        for(unsigned budget=0;budget<10000000&&_usb_rdtsc()-start<ticks;++budget)__asm__ volatile("pause");
    }
};
static Access access;
static constinit net::rtl8168::Controller<Access> controller(access);
static NetworkAdapterInfo diagnostic={NET_ADAPTER_VERSION,NET_BACKEND_NONE,NET_ADAPTER_ABSENT};
static uint64_t dma;static unsigned attempts;static PciConfigAccess pci;
static NetworkDevice selected{};static uint16_t command_seed;
static bool maintenance=false;
static void log(const char* label,uint64_t value){char text[32];print((char*)label);to_hex(value,text);print(text);}
static uint16_t config(unsigned reg){return pci.r16(reg);}
static void config(unsigned reg,uint16_t value){pci.w16(reg,value);}
static void disable_master(){config(4,(config(4)|0x400u)&~4u);}
static void refresh(){
    diagnostic.error=controller.error;diagnostic.xid=controller.xid;diagnostic.mac_version=controller.xid&&net::rtl8168::mac_version(controller.xid<<20)?42:0;
    diagnostic.phy_id=controller.phy_id;diagnostic.tx_errors=controller.tx_errors;diagnostic.rx_errors=controller.rx_errors;
    diagnostic.timeouts=controller.timeouts;diagnostic.resets=controller.resets;
    diagnostic.speed_mbps=controller.link_up()?controller.speed():0;
    diagnostic.full_duplex=controller.link_up()&&(access.r8(0x6c)&1);
}
static bool discover(uint64_t base,uint8_t start,uint8_t target_bus,uint8_t target_slot,uint8_t target_function,NetworkDevice& device){
    if(attempts==4||controller.ready||controller.dma_exposed)return false;
    pci={base,start,target_bus,target_slot,target_function};
    access.mmio=0;controller.clear();
    diagnostic={};diagnostic.version=NET_ADAPTER_VERSION;diagnostic.backend=NET_BACKEND_RTL8168;diagnostic.state=NET_ADAPTER_PROBING;
    // No register access on a bridge, broken capability chain or an invalid BAR.
    net::rtl8168::Bar bar;
    if((device.header_type&127)||(device.flags&NET_DEVICE_CAP_INVALID)||!net::rtl8168::memory_bar(device.bars,bar)){
        diagnostic.error=net::rtl8168::pci_configuration;diagnostic.state=NET_ADAPTER_FAILED;
        print((char*)"Network: RTL8168 invalid PCI configuration/BAR");return false;
    }
    uint16_t old_command=config(4),old_pm=0;bool powered=false;
    access.cycles_per_us=_usb_tsc_hz()/1000000;if(!access.cycles_per_us)access.cycles_per_us=3000;
    if(device.pm_cap){old_pm=config(device.pm_cap+4);if(old_pm&3){
        config(device.pm_cap+4,old_pm&~0x8003u);access.delay_us(10000);powered=true;
        if(config(device.pm_cap+4)&3){diagnostic.error=net::rtl8168::pci_configuration;diagnostic.state=NET_ADAPTER_FAILED;return false;}
    }}
    config(4,(old_command|0x402u)&~4u); // MMIO, suppress INTx, no DMA until rings are ready.
    uint64_t address=mmio_base+attempts++*0x10000;
    {TtyIrqGuard guard;map_mmio_region(bar.address&~4095ull,address,4096);}
    access.mmio=address+(bar.address&4095);
    // A previous unsupported/failed candidate must not carry state into this one.
    if(!controller.identify()){
        refresh();diagnostic.state=controller.error==net::rtl8168::unsupported_xid?NET_ADAPTER_UNSUPPORTED:NET_ADAPTER_FAILED;
        log("Network: RTL8168 XID not activated",controller.xid);config(4,old_command);
        if(powered)config(device.pm_cap+4,old_pm&~0x8000u);return false;
    }
    log("Network: RTL8168GU XID",controller.xid);device.driver=NET_BACKEND_RTL8168;
    selected=device;command_seed=old_command;
    // Suppress firmware MSI/MSI-X as well as INTx; polling owns no interrupt vector.
    if(device.msi_cap)config(device.msi_cap+2,config(device.msi_cap+2)&~1u);
    if(device.msix_cap)config(device.msix_cap+2,(config(device.msix_cap+2)&~0x8000u)|0x4000u);
    if(device.pcie_cap)config(device.pcie_cap+0x10,config(device.pcie_cap+0x10)&~0x103u);
    bool initialized=controller.prepare();
    if(initialized){dma=alloc_phys_pages(net::rtl8168::dma_pages);
        initialized=controller.bind(dma?(uint8_t*)(HHDM+dma):nullptr,dma);
    }
    if(initialized){config(4,config(4)|6u);initialized=controller.start();}
    if(!initialized){
        access.w16(0x3c,0);access.w8(0x50,0);access.w8(0x37,0);disable_master();
        // Never recycle memory after publishing its physical address to hardware.
        if(dma&&!controller.dma_exposed){free_phys_pages(dma,net::rtl8168::dma_pages);dma=0;}
        diagnostic.state=NET_ADAPTER_FAILED;refresh();log("Network: RTL8168 initialization error",diagnostic.error);return false;
    }
    diagnostic.state=NET_ADAPTER_READY;refresh();log("Network: RTL8168 PHY identity",controller.phy_id);
    print((char*)"Network: RTL8168GU ready (experimental, ROM PHY firmware)");return true;
}
static NetworkAdapterInfo snapshot(){if(!maintenance&&diagnostic.backend==NET_BACKEND_RTL8168&&access.mmio)refresh();return diagnostic;}
static bool park(){maintenance=true;disable_master();bool stopped=controller.stop();refresh();return stopped;}
static bool recover(){
    maintenance=true;diagnostic.state=NET_ADAPTER_PROBING;
    bool identity_ok=false;
    auto failed=[&](){if(identity_ok)disable_master();controller.ready=false;controller.fault=true;diagnostic.state=NET_ADAPTER_FAILED;refresh();maintenance=false;return false;};
    if(pci.r32(0)!=0x816810ec||pci.r32(0x2c)!=((uint32_t)selected.subsystem_device<<16|selected.subsystem_vendor)){
        controller.error=net::rtl8168::pci_configuration;return failed();
    }
    identity_ok=true;
    config(4,(command_seed|0x400u)&~7u);
    if(selected.pm_cap){uint16_t pm=config(selected.pm_cap+4);config(selected.pm_cap+4,pm&~0x8003u);access.delay_us(10000);
        if(config(selected.pm_cap+4)&3){controller.error=net::rtl8168::pci_configuration;return failed();}}
    // Firmware may reset BARs in S3. Restore only this selected function's
    // boot-reserved resources, with all decoding and DMA disabled.
    for(unsigned i=0;i<6;++i){uint32_t low=selected.bars[i];
        if(!(low&1)&&(low&6)==4&&i<5){pci.w32(0x14+4*i,selected.bars[i+1]);pci.w32(0x10+4*i,low);++i;}
        else pci.w32(0x10+4*i,low);
    }
    for(unsigned i=0;i<6;++i)if(pci.r32(0x10+4*i)!=selected.bars[i]){controller.error=net::rtl8168::pci_configuration;return failed();}
    config(4,(command_seed|0x402u)&~4u);
    if(selected.msi_cap)config(selected.msi_cap+2,config(selected.msi_cap+2)&~1u);
    if(selected.msix_cap)config(selected.msix_cap+2,(config(selected.msix_cap+2)&~0x8000u)|0x4000u);
    if(selected.pcie_cap)config(selected.pcie_cap+0x10,config(selected.pcie_cap+0x10)&~0x103u);
    if(!controller.restart([](){config(4,config(4)|6u);}))return failed();
    diagnostic.state=NET_ADAPTER_READY;refresh();maintenance=false;return true;
}
template<class Receive> static void poll(uint8_t* packet,Receive receive){
    bool failed=controller.fault;controller.poll(packet,receive);
    if(!failed&&controller.fault){disable_master();diagnostic.state=NET_ADAPTER_FAILED;print((char*)"Network: RTL8168 stopped after device/PCI error");}
}
}
#endif
