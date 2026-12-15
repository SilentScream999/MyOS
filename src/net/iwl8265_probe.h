#ifndef WYZAR_IWL8265_PROBE_H
#define WYZAR_IWL8265_PROBE_H
#include "../core/network_abi.h"

// A bounded, reversible pre-firmware access check, not a wireless data driver.
// Register facts: FreeBSD releng/14.2 sys/dev/iwm/if_iwmreg.h and
// if_iwm_pcie_trans.c; identity: Linux v6.12 iwlwifi/pcie/drv.c.
// No firmware, DMA addresses, reset, RF transmission or peripheral-bus access.
namespace net::iwl8265 {
constexpr unsigned hw_if=0x000,reset=0x020,gp=0x024,hw_rev=0x028;
constexpr uint32_t nic_ready=0x00400000,init_done=4,access_request=8;
constexpr uint32_t clock_ready=1,going_to_sleep=16,radio_enabled=0x08000000;
enum Error : unsigned {ok,unsupported,pci_invalid,power_state,device_lost,
    ownership_timeout,clock_timeout,access_timeout,restore_failed};
struct Result {
    bool found=false,matched=false,complete=false,restored=false,changed=false,csr_read=false;
    unsigned error=ok,wait_us=0;
    uint32_t revision=0,interface=0,control=0,reset_state=0;
};
inline bool matches(const NetworkDevice& device){
    return device.vendor_id==0x8086&&device.device_id==0x24fd&&device.base_class==2&&
        device.subclass==0x80&&!device.prog_if&&device.subsystem_vendor==0x8086&&device.subsystem_device==0x1130&&device.revision==0x88;
}
inline bool bar_address(const NetworkDevice& device,uint64_t& address){
    uint32_t low=device.bars[0];unsigned type=(low>>1)&3;
    if(!low||low==0xffffffffu||(low&1)||(type!=0&&type!=2))return false;
    address=low&~15u;if(type==2)address|=(uint64_t)device.bars[1]<<32;
    return address>=4096&&!(address&4095)&&address<=0x000ffffffffff000ull;
}
template<class Pci,class Io> Result probe(const NetworkDevice& device,Pci& pci,Io& io){
    Result result{};result.found=true;result.matched=matches(device);
    if(!result.matched){result.error=unsupported;return result;}
    uint64_t address=0;
    if((device.header_type&127)||(device.flags&NET_DEVICE_CAP_INVALID)||!bar_address(device,address)||
       pci.r32(0)!=0x24fd8086u||pci.r32(0x2c)!=0x11308086u||
       pci.r32(8)!=((uint32_t)device.base_class<<24|(uint32_t)device.subclass<<16|(uint32_t)device.prog_if<<8|device.revision)||
       pci.r32(0x10)!=device.bars[0]||((device.bars[0]&6)==4&&pci.r32(0x14)!=device.bars[1])){
        result.error=pci_invalid;return result;
    }
    // This first checkpoint deliberately leaves D-state transitions to a later
    // transport stage: no speculative power writes on a sleeping controller.
    if(device.pm_cap&&(pci.r16(device.pm_cap+4)&3)){result.error=power_state;return result;}
    const uint16_t command=pci.r16(4);
    const uint16_t msi=device.msi_cap?pci.r16(device.msi_cap+2):0;
    const uint16_t msix=device.msix_cap?pci.r16(device.msix_cap+2):0;
    bool changed=false,registers=false;
    uint32_t original_interface=0,original_control=0;
    auto alive=[&](){return pci.r32(0)==0x24fd8086u;};
    auto park=[&](){
        // If register restoration cannot be verified, keep DMA and interrupt
        // delivery off instead of reactivating an uncertain controller state.
        pci.w16(4,(command|0x400u)&~4u);
        if(device.msi_cap)pci.w16(device.msi_cap+2,msi&~1u);
        if(device.msix_cap)pci.w16(device.msix_cap+2,(msix&~0x8000u)|0x4000u);
    };
    auto restore=[&](){
        if(!changed)return;
        if(!alive()){result.error=device_lost;return;}
        bool good=true;
        if(registers){
            uint32_t value=io.read(gp);
            if(value==0xffffffffu)good=false;
            else{io.write(gp,(value&~(init_done|access_request))|(original_control&(init_done|access_request)));
                uint32_t after=io.read(gp);good=after!=0xffffffffu&&(after&(init_done|access_request))==(original_control&(init_done|access_request));}
            value=io.read(hw_if);
            if(value==0xffffffffu)good=false;
            else{io.write(hw_if,(value&~nic_ready)|(original_interface&nic_ready));
                uint32_t after=io.read(hw_if);good=after!=0xffffffffu&&((after&nic_ready)==(original_interface&nic_ready))&&good;}
        }
        if(!good){park();result.error=restore_failed;return;}
        // Restore decoding last. No DMA address has been exposed to the device.
        if(device.msi_cap)pci.w16(device.msi_cap+2,msi);
        if(device.msix_cap)pci.w16(device.msix_cap+2,msix);
        pci.w16(4,command);
        good=(pci.r16(4)==command)&&good;
        if(device.msi_cap)good=(pci.r16(device.msi_cap+2)==msi)&&good;
        if(device.msix_cap)good=(pci.r16(device.msix_cap+2)==msix)&&good;
        result.restored=good;if(!good){park();result.error=restore_failed;}
    };
    auto fail=[&](unsigned reason){result.error=reason;restore();return result;};
    changed=true;result.changed=true;
    pci.w16(4,(command|0x402u)&~4u); // MMIO on; INTx masked; bus mastering off.
    if(device.msi_cap)pci.w16(device.msi_cap+2,msi&~1u);
    if(device.msix_cap)pci.w16(device.msix_cap+2,(msix&~0x8000u)|0x4000u);
    if((pci.r16(4)&0x406u)!=0x402u||
       (device.msi_cap&&(pci.r16(device.msi_cap+2)&1))||
       (device.msix_cap&&(pci.r16(device.msix_cap+2)&0x8000)))return fail(pci_invalid);
    if(!io.map(address))return fail(pci_invalid);
    original_interface=io.read(hw_if);original_control=io.read(gp);
    result.interface=original_interface;result.control=original_control;
    result.revision=io.read(hw_rev);result.reset_state=io.read(reset);
    result.csr_read=true;
    if(original_interface==0xffffffffu||original_control==0xffffffffu||result.revision==0xffffffffu||result.reset_state==0xffffffffu)
        return fail(device_lost);
    registers=true;
    auto wait=[&](unsigned reg,uint32_t mask,uint32_t expected,unsigned limit){
        for(unsigned spent=0;;spent+=10){
            uint32_t value=io.read(reg);
            if(value==0xffffffffu){result.error=device_lost;return false;}
            if(reg==hw_if)result.interface=value;else if(reg==gp)result.control=value;
            if((value&mask)==expected)return true;
            if(spent>=limit)return false;
            io.delay_us(10);result.wait_us+=10;
        }
    };
    io.write(hw_if,original_interface|nic_ready);
    if(!wait(hw_if,nic_ready,nic_ready,50))return fail(result.error?result.error:ownership_timeout);
    uint32_t control=io.read(gp);if(control==0xffffffffu)return fail(device_lost);
    io.write(gp,control|init_done);io.delay_us(2);result.wait_us+=2;
    if(!wait(gp,clock_ready,clock_ready,25000))return fail(result.error?result.error:clock_timeout);
    control=io.read(gp);if(control==0xffffffffu)return fail(device_lost);
    io.write(gp,control|access_request);io.delay_us(2);result.wait_us+=2;
    if(!wait(gp,clock_ready|going_to_sleep,clock_ready,15000))return fail(result.error?result.error:access_timeout);
    result.interface=io.read(hw_if);result.control=io.read(gp);
    if(result.interface==0xffffffffu||result.control==0xffffffffu)return fail(device_lost);
    result.complete=true;restore();return result;
}
inline const char* error_text(unsigned error){
    const char* names[]={"none","unsupported hardware identity","invalid or changed PCI configuration",
        "controller is not in D0; power transition not attempted","device/MMIO unavailable",
        "NIC ownership not granted","MAC clock wake timed out","MAC access wake timed out",
        "probe state could not be fully restored"};
    return error<sizeof(names)/sizeof(names[0])?names[error]:"unknown";
}
}
#endif
