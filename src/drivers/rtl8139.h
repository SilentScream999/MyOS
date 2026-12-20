#ifndef WYZAR_RTL8139_H
#define WYZAR_RTL8139_H
#include "../net/stack.h"
#include "../net/services.h"
#include "../net/sockets.h"
#include "../net/profile.h"
#include "../net/device_inventory.h"
#include "../core/irq_spinlock.h"
#include "rtl8168.h"
#include "iwl8265.h"
#include "../arch/device_irq.h"
#include "../net/recovery.h"
#include "../core/user_memory.h"
// Legacy C-mode DMA layout: a wrapping 64 KiB RX ring followed by four TX buffers.
// Register reference: QEMU v9.2.0 hw/net/rtl8139.c and Realtek 8139PG.
namespace ethernet {
static net::Stack stack;
static net::Services services;
static net::SocketTable sockets;
static net::DeviceInventory inventory;
static RecursiveSpinLock lock;
static constexpr unsigned rx_bytes=65536,tx_base=rx_bytes,dma_pages=18;
static_assert(dma_pages*4096>=tx_base+4*2048);
static constexpr uint32_t rx_config=(7u<<13)|(3u<<11)|(7u<<8)|0x0a;
static uint32_t rx_overruns;
static uint16_t io;
static uint64_t dma;
static unsigned rx_offset,tx_slot;
static bool ready,link;
static bool wireless_selected=false,wired_ready=false;static uint8_t wired_mac[6]{};
static uint64_t next_wireless_keepalive=0;
static void wireless_hooks();
static void wireless_pump();
static bool wireless_link(bool,const uint8_t*);
static unsigned backend=NET_BACKEND_NONE;
static NetworkRuntimeInfo runtime={NET_RUNTIME_VERSION};
static net::Recovery recovery;
static PciConfigAccess legacy_pci;
static pci_msi::Route interrupt_route;
static int selected_index=-1;static unsigned msi_vector=0;
static bool hardware_failed=false,service_pending=true,service_waiting=false;
static bool device_parked=false;
static net::InterruptHealth interrupt_health;static bool interrupt_fallback_report=false;
static Task* service_thread=nullptr;static uint32_t legacy_error=0;
static void wake_service(){
    TtyIrqGuard guard;service_pending=true;
    if(service_waiting&&service_thread&&service_thread->state==TaskState::BLOCKED){
        service_thread->wake_at_tick=0;service_thread->state=TaskState::READY;++runtime.wakeups;
    }
}
static void task_departed(uint32_t){if(ready)wake_service();}
static void setup_interrupts();
static void disable_interrupts(bool mask_device=true);
static void use_polling(){disable_interrupts();runtime.interrupt_mode=NET_IRQ_POLL;runtime.vector=0;interrupt_fallback_report=true;wake_service();}
static uint32_t owner;
static NetworkProfile profile=net::default_profile(),saved_profile=net::default_profile();
static bool profile_loaded,profile_saved,profile_invalid,profile_persistent,profile_saving,profile_override;
static constexpr const char* profile_path="/etc/network.cfg";
static uint8_t packet[1514];
static void apply_profile(){
    if(!ready||wireless_selected)return;
    if(profile.automatic)services.enable_dhcp(g_tick_count);
    else{services.configure(profile.address,profile.mask,profile.gateway);services.dns_server=profile.dns_server;}
    sockets.tick(g_tick_count);owner=0;wake_service();
}
static NetworkProfile profile_snapshot(){
    NetworkProfile result=profile;result.flags=0;
    if(profile_saved&&!profile_override&&net::same_profile(profile,saved_profile))result.flags|=NET_PROFILE_SAVED;
    if(profile_invalid)result.flags|=NET_PROFILE_INVALID;
    if(!profile_persistent)result.flags|=NET_PROFILE_VOLATILE;return result;
}
static void load_profile(bool persistent){
    if(profile_loaded)return;
    NetworkProfile candidate=net::default_profile();bool found=false,invalid=false;
    {storage_guard storage;file config{};
        if(vfs_open(profile_path,0,&config)==0){char bytes[192];uint64_t size=config.vn->size;
            found=size&&size<=sizeof(bytes)&&vfs_read(&config,bytes,size)==size&&net::parse_profile(bytes,(unsigned)size,candidate);
            invalid=!found;vfs_close(&config);
        }
    }
    IrqSpinGuard guard(lock);profile=found?candidate:net::default_profile();saved_profile=profile;
    profile_saved=found;profile_invalid=invalid;profile_persistent=persistent;profile_loaded=true;apply_profile();
    print((char*)(invalid?"Network: invalid saved profile; using DHCP":profile.automatic?"Network: automatic DHCP enabled":"Network: saved static profile applied"));
}
static uint8_t r8(unsigned reg){uint8_t v;uint16_t port=io+reg;__asm__ volatile("inb %1,%0":"=a"(v):"Nd"(port):"memory");return v;}
static uint16_t r16(unsigned reg){uint16_t v,port=io+reg;__asm__ volatile("inw %1,%0":"=a"(v):"Nd"(port):"memory");return v;}
static uint32_t r32(unsigned reg){uint32_t v;uint16_t port=io+reg;__asm__ volatile("inl %1,%0":"=a"(v):"Nd"(port):"memory");return v;}
static void w8(unsigned reg,uint8_t v){uint16_t port=io+reg;__asm__ volatile("outb %0,%1"::"a"(v),"Nd"(port):"memory");}
static void w16(unsigned reg,uint16_t v){uint16_t port=io+reg;__asm__ volatile("outw %0,%1"::"a"(v),"Nd"(port):"memory");}
static void w32(unsigned reg,uint32_t v){uint16_t port=io+reg;__asm__ volatile("outl %0,%1"::"a"(v),"Nd"(port):"memory");}
static bool transmit(void*,const uint8_t* data,unsigned length){
    if(length>1514||length<14||!ready||!link)return false;
    if(wireless_selected){IrqSpinGuard guard(wifi::boot_lock);return wifi::data_pipe.emit(data,length);}
    if(hardware_failed||device_parked||recovery.requested||recovery.busy||recovery.suspended)return false;
    if(backend==NET_BACKEND_RTL8168)return rtl8168_driver::controller.send(data,length);
    unsigned slot=tx_slot;
    if(!(r32(0x10+slot*4)&0x2000))return false;
    auto* target=(uint8_t*)(HHDM+dma+tx_base+slot*2048);
    unsigned padded=length<60?60:length;net::copy(target,data,length);
    for(unsigned i=length;i<padded;++i)target[i]=0;
    __asm__ volatile("mfence":::"memory");
    w32(0x10+slot*4,(32u<<16)|padded);tx_slot=(slot+1)%4;return true;
}
static void start_services(){
    stack.send=transmit;wired_ready=ready;net::copy(wired_mac,stack.mac,6);wireless_hooks();
    uint32_t seed,high;__asm__ volatile("rdtsc":"=a"(seed),"=d"(high));
    services.initialize(stack,seed^high^((uint32_t)stack.mac[4]<<8)^stack.mac[5]);
    sockets.initialize(services,seed^high^0x8139c0de);
    services.link_event(link,g_tick_count);if(profile_loaded)apply_profile();
}
static void discover(uint64_t base,uint16_t segment,uint8_t start,uint8_t bus,uint8_t dev,uint8_t fn,uint32_t id){
    int entry=inventory.capture(segment,bus,dev,fn,[&](unsigned reg){return pci_cfg_read32(base,start,bus,dev,fn,(uint16_t)reg);});
    if(entry>=0)wifi::discover(base,start,inventory.devices[entry]);
    if(entry>=0&&id==0x816810ec&&inventory.devices[entry].subclass==0&&!ready){
        if(rtl8168_driver::discover(base,start,bus,dev,fn,inventory.devices[entry])){
            backend=NET_BACKEND_RTL8168;net::copy(stack.mac,rtl8168_driver::controller.mac,6);
            ready=true;link=rtl8168_driver::controller.link_up();inventory.devices[entry].flags|=NET_DEVICE_ACTIVE;selected_index=entry;
            start_services();setup_interrupts();
        }return;
    }
    if(id!=0x813910ec||((pci_cfg_read32(base,start,bus,dev,fn,8)>>16)&255)!=0)return;
    if(entry<0)return;
    if((pci_cfg_read32(base,start,bus,dev,fn,12)>>16)&127)return;
    if(entry>=0)inventory.devices[entry].driver=NET_BACKEND_RTL8139;
    if(ready)return;
    uint32_t bar=pci_cfg_read32(base,start,bus,dev,fn,0x10);
    if(!(bar&1)||(bar&~3u)<0x100||(bar&~3u)>0xff00){print((char*)"Network: RTL8139 has no usable I/O BAR");return;}
    io=(uint16_t)(bar&~3u);
    uint16_t command=pci_cfg_read16(base,start,bus,dev,fn,4);
    pci_cfg_write16(base,start,bus,dev,fn,4,command|0x405); // I/O + bus master; mask INTx.
    w16(0x3c,0);w8(0x52,0);w8(0x37,0x10);
    unsigned reset=0;for(;reset<100000;++reset)if(!(r8(0x37)&0x10))break;
    if(reset==100000){print((char*)"Network: RTL8139 reset timed out");pci_cfg_write16(base,start,bus,dev,fn,4,command);return;}
    dma=alloc_phys_pages(dma_pages);
    if(!dma||dma>0x100000000ull-dma_pages*4096){
        if(dma)free_phys_pages(dma,dma_pages);dma=0;pci_cfg_write16(base,start,bus,dev,fn,4,command);
        print((char*)"Network: RTL8139 needs DMA below 4 GiB");return;
    }
    for(unsigned i=0;i<6;++i)stack.mac[i]=r8(i);
    w32(0x30,(uint32_t)dma);for(unsigned i=0;i<4;++i)w32(0x20+4*i,(uint32_t)(dma+tx_base+2048*i));
    w8(0x37,0x0c);w32(0x40,(3u<<24)|(6u<<8));
    // 64 KiB mode always wraps packets. Stage split payloads before releasing CAPR.
    w32(0x44,rx_config);
    w16(0x38,0xfff0);w16(0x3e,0xffff);ready=true;link=(r16(0x64)&4)!=0;
    if(entry>=0)inventory.devices[entry].flags|=NET_DEVICE_ACTIVE;
    backend=NET_BACKEND_RTL8139;legacy_pci={base,start,bus,dev,fn};selected_index=entry;start_services();setup_interrupts();
    print((char*)"Network: RTL8139 ready");
}
static PciConfigAccess& pci(){return backend==NET_BACKEND_RTL8168?rtl8168_driver::pci:legacy_pci;}
static uint16_t interrupt_status(){return backend==NET_BACKEND_RTL8168?rtl8168_driver::access.r16(0x3e):r16(0x3e);}
static void interrupt_mask(uint16_t value){
    if(backend==NET_BACKEND_RTL8168){rtl8168_driver::access.w16(0x3c,value);(void)rtl8168_driver::access.r16(0x3c);}
    else{w16(0x3c,value);(void)r16(0x3c);}
}
static bool receive_pending(){
    if(wireless_selected||!ready||hardware_failed||device_parked||recovery.requested||recovery.busy||recovery.suspended)return false;
    return backend==NET_BACKEND_RTL8168?rtl8168_driver::controller.pending():!(r8(0x37)&1);
}
static void interrupt(){
    if(wireless_selected||!ready||device_parked||recovery.busy||recovery.suspended||hardware_failed)return;
    uint16_t status=interrupt_status();if(!status){
        // An unclaimed shared INTx line must not starve its polling owner.
        if(runtime.interrupt_mode==NET_IRQ_PIC&&interrupt_health.stray())use_polling();return;
    }interrupt_health.claimed();
    // Mask before EOI, preserve latched causes for the worker, never take its
    // lock or process frames on an interrupted application/kernel stack.
    interrupt_mask(0);++runtime.interrupts;wake_service();
}
static constexpr uint16_t interrupt_events=0x807f;
static void disable_interrupts(bool mask_device){
    if(!ready)return;if(mask_device)interrupt_mask(0);
    auto& config=pci();uint32_t expected=backend==NET_BACKEND_RTL8168?0x816810ec:0x813910ec;
    if(config.r32(0)==expected){interrupt_route.disable(config);config.w16(4,config.r16(4)|0x400u);}
    if(runtime.interrupt_mode==NET_IRQ_PIC&&runtime.vector>=32&&runtime.vector<48&&g_irq_handlers[runtime.vector-32]==interrupt)irq_unregister(runtime.vector-32);
}
static void setup_interrupts(){
    if(selected_index<0||!ready)return;TtyIrqGuard guard;
    auto& device=inventory.devices[selected_index];auto& config=pci();
    interrupt_health={};interrupt_health.last=runtime.interrupts;
    interrupt_mask(0);
    if(device.msi_cap&&(!msi_vector?(msi_vector=device_irq::allocate(interrupt)):device_irq::prepare())&&
       interrupt_route.enable(config,device.msi_cap,device_irq::destination,msi_vector)){
        runtime.interrupt_mode=NET_IRQ_MSI;runtime.vector=msi_vector;config.w16(4,config.r16(4)|0x400u);
        print((char*)"Network: MSI worker notifications enabled");
    }else if((!device.msi_cap||!(config.r16(device.msi_cap+2)&1))&&
             device.interrupt_line>=3&&device.interrupt_line<16&&device.interrupt_line!=7&&device.interrupt_line!=8&&device.interrupt_line!=9&&
             device.interrupt_line!=12&&device.interrupt_line!=13&&device.interrupt_line!=15&&
             (!g_irq_handlers[device.interrupt_line]||g_irq_handlers[device.interrupt_line]==interrupt)){
        irq_register(device.interrupt_line,interrupt);config.w16(4,config.r16(4)&~0x400u);
        runtime.interrupt_mode=NET_IRQ_PIC;runtime.vector=32+device.interrupt_line;
        print((char*)"Network: PIC worker notifications enabled");
    }else{runtime.interrupt_mode=NET_IRQ_POLL;runtime.vector=0;config.w16(4,config.r16(4)|0x400u);}
    wake_service();
}
static void arm_interrupts(){
    if(wireless_selected||!runtime.interrupt_mode||hardware_failed||device_parked||recovery.requested||recovery.busy||recovery.suspended)return;
    if(receive_pending()){service_pending=true;return;}
    interrupt_mask(interrupt_events);
    // An MSI is an edge: close the race between the final drain and unmasking.
    if((interrupt_status()&interrupt_events)||receive_pending()){interrupt_mask(0);service_pending=true;}
}
static void poll(){
    if(backend==NET_BACKEND_RTL8168){
        auto& device=rtl8168_driver::controller;
        link=device.link_up();services.link_event(link,g_tick_count);
        uint64_t errors=device.rx_errors;
        rtl8168_driver::poll(packet,[](const uint8_t* bytes,unsigned length){stack.receive(bytes,length,g_tick_count);});
        if(device.fault){hardware_failed=true;recovery.fault(g_tick_count);}
        stack.dropped+=device.rx_errors-errors;
        link=device.link_up();services.link_event(link,g_tick_count);
        if(link){services.tick(g_tick_count);stack.tick(g_tick_count);}return;
    }
    uint16_t events=r16(0x3e);
    if(events==0xffff||(events&0x8000)){
        hardware_failed=true;legacy_error=net::rtl8168::device_lost;w16(0x3c,0);legacy_pci.w16(4,(legacy_pci.r16(4)|0x400u)&~4u);
        link=false;services.link_event(false,g_tick_count);recovery.fault(g_tick_count);return;
    }
    link=(r16(0x64)&4)!=0;
    services.link_event(link,g_tick_count);
    if(!link){w16(0x3e,0xffff);return;}
    if(r16(0x3e)&0x50){
        // Discard the overrun ring; never parse potentially overwritten frames.
        ++rx_overruns;++stack.dropped;w8(0x37,4);rx_offset=0;w32(0x30,(uint32_t)dma);
        w8(0x37,12);w32(0x44,rx_config);w16(0x38,0xfff0);
    }
    for(unsigned budget=0;budget<64&&!(r8(0x37)&1);++budget){
        __asm__ volatile("lfence":::"memory");
        auto* data=(volatile uint8_t*)(HHDM+dma+rx_offset);
        unsigned status=data[0]|data[1]<<8,length=data[2]|data[3]<<8;
        if(length==0xfff0)break; // DMA publication not complete yet.
        if(length<18||length>1518||!(status&1)||(status&0x3e)){
            ++stack.dropped;w8(0x37,4);rx_offset=0;w8(0x37,12);
            w32(0x44,rx_config);w16(0x38,0xfff0);break;
        }
        auto* ring=(volatile uint8_t*)(HHDM+dma);
        for(unsigned i=0;i<length-4;++i)packet[i]=ring[(rx_offset+4+i)&(rx_bytes-1)];
        rx_offset=(rx_offset+length+4+3)&~3u;rx_offset%=rx_bytes;
        w16(0x38,(uint16_t)(rx_offset-16));
        stack.receive(packet,length-4,g_tick_count);
    }
    w16(0x3e,0xffff);services.tick(g_tick_count);stack.tick(g_tick_count);
}
static bool restart_legacy(){
    auto& config=legacy_pci;
    if(config.r32(0)!=0x813910ec){legacy_error=net::rtl8168::pci_configuration;return false;}
    config.w16(4,(config.r16(4)|0x400u)&~7u);config.w32(0x10,inventory.devices[selected_index].bars[0]);
    config.w16(4,(config.r16(4)|0x401u)&~4u);w16(0x3c,0);w8(0x52,0);w8(0x37,0x10);
    unsigned i=0;for(;i<10000;++i){if(!(r8(0x37)&0x10))break;rtl8168_driver::access.delay_us(10);}
    if(i==10000){legacy_error=net::rtl8168::reset_timeout;return false;}
    for(unsigned n=0;n<6;++n)if(r8(n)!=stack.mac[n]){legacy_error=net::rtl8168::invalid_mac;return false;}
    rx_offset=tx_slot=0;w32(0x30,(uint32_t)dma);
    for(unsigned n=0;n<4;++n)w32(0x20+n*4,(uint32_t)(dma+tx_base+n*2048));
    config.w16(4,config.r16(4)|5u);w8(0x37,12);w32(0x40,(3u<<24)|(6u<<8));w32(0x44,rx_config);
    w16(0x38,0xfff0);w16(0x3e,0xffff);legacy_error=0;return true;
}
static void recover_if_due(){
    {IrqSpinGuard guard(lock);
        if(wireless_selected||profile_saving||!recovery.begin(g_tick_count))return;
        // After firmware sleep, old MMIO may no longer decode. Suppress PCI
        // delivery first; the backend restores/verifies BARs before MAC access.
        disable_interrupts(false);link=false;services.link_event(false,g_tick_count);sockets.tick(g_tick_count);owner=0;
    }
    // IRQs stay enabled during bounded MAC/PHY waits. User operations see busy;
    // no IRQ lock or filesystem lock is held while the device is resetting.
    bool success=backend==NET_BACKEND_RTL8168?rtl8168_driver::recover():restart_legacy();
    {IrqSpinGuard guard(lock);recovery.finish(success,g_tick_count);hardware_failed=!success;
        if(success){device_parked=false;link=backend==NET_BACKEND_RTL8168?rtl8168_driver::controller.link_up():(r16(0x64)&4)!=0;
            setup_interrupts();services.link_event(link,g_tick_count);if(profile_loaded)apply_profile();
        }else if(pci().r32(0)==(backend==NET_BACKEND_RTL8168?0x816810ec:0x813910ec))pci().w16(4,(pci().r16(4)|0x400u)&~4u);
        wake_service();
    }
}
struct SleepNetwork {
    bool parked=false,wifi_parked=false;
    bool park(){
        if(!wifi::begin_sleep())return false;wifi_parked=true;
        {IrqSpinGuard guard(lock);if(!ready)return true;if(profile_saving||recovery.busy||recovery.suspended)return false;
            recovery.suspended=true;device_parked=true;disable_interrupts();link=false;services.link_event(false,g_tick_count);sockets.tick(g_tick_count);owner=0;parked=true;++runtime.suspend_count;
        }
        if(backend==NET_BACKEND_RTL8168)return rtl8168_driver::park();
        legacy_pci.w16(4,(legacy_pci.r16(4)|0x400u)&~4u);w8(0x37,0);return (r8(0x37)&12)==0;
    }
    ~SleepNetwork(){if(wifi_parked)wifi::end_sleep();if(parked){IrqSpinGuard guard(lock);recovery.suspended=false;recovery.request();++runtime.resume_count;wake_service();}}
};
static void service(){
    {TtyIrqGuard guard;service_thread=g_current_task;}asm volatile("sti":::"memory");
    for(;;){bool active=false;{
        IrqSpinGuard guard(lock);bool notified=service_pending;service_pending=false;
        if(interrupt_fallback_report){interrupt_fallback_report=false;print((char*)"Network: interrupt delivery unavailable/shared; using polling");}
        if(!notified)++runtime.watchdog_polls;
        if(!wireless_selected&&!notified&&runtime.interrupt_mode&&!recovery.requested&&!recovery.suspended&&!recovery.busy&&!hardware_failed){
            bool arrived=(interrupt_status()&interrupt_events)||receive_pending();
            if(interrupt_health.watchdog(arrived,runtime.interrupts))use_polling();
        }
        if(wired_ready&&!wireless_selected&&!recovery.requested&&!recovery.suspended&&!recovery.busy&&!hardware_failed){poll();runtime.last_service_tick=g_tick_count;}
        if(wireless_selected){wireless_pump();services.tick(g_tick_count);stack.tick(g_tick_count);}
        sockets.tick(g_tick_count);
        bool pending=receive_pending();if(pending)++runtime.rx_budget_exhausted;
        active=!recovery.suspended&&(services.fast()||sockets.tcp.fast()||pending);
        auto alive=[](uint32_t pid){Task* t=g_task_list;
            if(t)do{if(t->pid==pid&&t->state!=TaskState::DEAD)return true;t=t->next;}while(t&&t!=g_task_list);return false;};
        // A dead client cannot pin the single experimental request slot.
        if(owner&&!alive(owner)){stack.cancel();services.cancel_kind(2);owner=0;}
        sockets.reap(alive);
        for(auto& endpoint:services.udp.endpoints){
            if(endpoint.owner&&!alive(endpoint.owner))services.close_udp(endpoint.owner,endpoint.handle);
        }
    }
        recover_if_due();
        {TtyIrqGuard guard;
            arm_interrupts();if(service_pending){yield();continue;}
            uint64_t deadline=g_tick_count+(wireless_selected?(active?1:10):active?10:runtime.interrupt_mode?1000:100);
            if(recovery.requested&&!recovery.suspended&&!profile_saving&&recovery.retry_at<deadline)deadline=recovery.retry_at;
            if(deadline<=g_tick_count)continue;
            service_thread->wake_at_tick=deadline;service_thread->state=TaskState::BLOCKED;service_waiting=true;
            while(service_thread->state==TaskState::BLOCKED){schedule();if(service_thread->state==TaskState::BLOCKED)scheduler_idle_halt();}
            service_waiting=false;
        }
    }
}
// One shared IPv4/socket stack, with an explicit, volatile Wi-Fi selection.
// The saved profile continues to describe Ethernet only. No lock is held by
// the Wi-Fi worker when entering these hooks.
static bool wireless_link(bool up,const uint8_t* mac){
    IrqSpinGuard guard(lock);
    if(up){
        if(profile_saving||recovery.busy||recovery.suspended||wireless_selected)return false;
        if(wired_ready)disable_interrupts();
        services.link_event(false,g_tick_count);services.clear_configuration(net::ConfigurationChanged);sockets.tick(g_tick_count);owner=0;
        wireless_selected=true;ready=link=true;net::copy(stack.mac,mac,6);stack.send=transmit;
        if(!services.network){services.initialize(stack,(uint32_t)g_tick_count^0x8265c0de);sockets.initialize(services,(uint32_t)g_tick_count);}
        services.wireless=true;services.enable_dhcp(g_tick_count);services.link_event(true,g_tick_count);next_wireless_keepalive=g_tick_count+20000;
    }else{
        if(!wireless_selected)return true;
        services.link_event(false,g_tick_count);services.clear_configuration(net::LinkLost);sockets.tick(g_tick_count);owner=0;
        services.wireless=false;wireless_selected=false;ready=wired_ready;link=false;net::copy(stack.mac,wired_mac,6);
        if(wired_ready){link=backend==NET_BACKEND_RTL8168?rtl8168_driver::controller.link_up():(r16(0x64)&4)!=0;
            services.link_event(link,g_tick_count);if(profile_loaded)apply_profile();setup_interrupts();}
    }
    for(unsigned i=0;i<inventory.count;++i){auto& device=inventory.devices[i];device.flags&=~NET_DEVICE_ACTIVE;
        bool wlan=device.vendor_id==0x8086&&device.device_id==0x24fd&&device.bus==wifi::selected.bus&&device.slot==wifi::selected.slot&&device.function==wifi::selected.function;
        if(wlan){device.driver=NET_BACKEND_IWL8265;if(wireless_selected)device.flags|=NET_DEVICE_ACTIVE;}
        if(!wireless_selected&&(int)i==selected_index&&wired_ready)device.flags|=NET_DEVICE_ACTIVE;
    }
    {IrqSpinGuard wifi_guard(wifi::boot_lock);wifi::selected_wireless=wireless_selected;}wake_service();return true;
}
static void wireless_receive(const uint8_t* p,unsigned bytes){IrqSpinGuard guard(lock);if(wireless_selected)stack.receive(p,bytes,g_tick_count);}
static void wireless_pump(){
    unsigned bytes=0;{IrqSpinGuard guard(wifi::boot_lock);bytes=wifi::data_pipe.ethernet_in.bytes;
        if(bytes){net::copy(packet,wifi::data_pipe.ethernet_in.data,bytes);net::wifi::private_clear(&wifi::data_pipe.ethernet_in,sizeof(wifi::data_pipe.ethernet_in));++wifi::data_pipe.info.ethernet_rx;}}
    if(bytes)stack.receive(packet,bytes,g_tick_count);
}
static void wireless_tick(NetworkWifiDataInfo& status,net::DhcpCounts& counts){
    IrqSpinGuard guard(lock);if(!wireless_selected)return;
    status.dhcp_state=services.dhcp_state;counts=services.dhcp_counts;
    if(stack.address&&services.dhcp_state==net::DhcpBound)status.flags|=NET_WIFI_DATA_DHCP_BOUND;
    if(!stack.address)return;
    if(!stack.gateway)status.flags|=NET_WIFI_DATA_GATEWAY_READY;
    else for(const auto& n:services.neighbors)if(n.address==stack.gateway&&n.until>g_tick_count)status.flags|=NET_WIFI_DATA_GATEWAY_READY;
    if(stack.address&&stack.gateway&&g_tick_count>=next_wireless_keepalive){const uint8_t all[6]={255,255,255,255,255,255};stack.arp(1,all,stack.gateway);next_wireless_keepalive=g_tick_count+20000;}
}
static void wireless_hooks(){
    wifi::link_hook=wireless_link;wifi::receive_hook=wireless_receive;wifi::tick_hook=wireless_tick;
    if(!services.network){stack.send=transmit;services.initialize(stack,(uint32_t)g_tick_count^0x8265c0de);sockets.initialize(services,(uint32_t)g_tick_count);}
}
using user_memory::user_range;
__attribute__((noinline)) static int64_t socket_control(uint64_t action,uint64_t buffer,uint64_t bytes){
    if(!g_current_task||action>WSOCK_INFO)return WSOCK_INVALID;
    bool output=action==WSOCK_ACCEPT||action==WSOCK_RECV;
    if(bytes!=sizeof(SocketRequest)||!user_range(buffer,bytes,output))return WSOCK_FAULT;
    SocketRequest request;net::copy(&request,(void*)buffer,sizeof(request));
    if(request.reserved0||request.reserved1||request.flags)return WSOCK_INVALID;
    if(action==WSOCK_SEND||action==WSOCK_RECV){
        if(request.length>WSOCK_IO_MAX)return WSOCK_INVALID;
        if(request.length&&!user_range(request.buffer,request.length,action==WSOCK_RECV))return WSOCK_FAULT;
    }
    if(action==WSOCK_POLL){
        if(request.count>WSOCK_POLL_MAX)return WSOCK_INVALID;
        if(request.count&&!user_range(request.buffer,request.count*sizeof(SocketPoll),true))return WSOCK_FAULT;
    }
    if(action==WSOCK_INFO&&(request.length!=sizeof(SocketInfo)||!user_range(request.buffer,sizeof(SocketInfo),true)))return WSOCK_FAULT;
    IrqSpinGuard guard(lock);if(!ready)return WSOCK_NET_DOWN;
    if(!wireless_selected&&hardware_failed&&recovery.exhausted&&(action==WSOCK_BIND||action==WSOCK_CONNECT||action==WSOCK_LISTEN||action==WSOCK_SEND))return WSOCK_NET_DOWN;
    if((profile_saving||(!wireless_selected&&(recovery.requested||recovery.busy||recovery.suspended||hardware_failed)))&&(action==WSOCK_BIND||action==WSOCK_CONNECT||action==WSOCK_LISTEN||action==WSOCK_SEND))return WSOCK_AGAIN;
    if(action==WSOCK_CONNECT||action==WSOCK_SEND||action==WSOCK_SHUTDOWN||action==WSOCK_CLOSE)wake_service();
    uint32_t pid=(uint32_t)g_current_task->pid;
    if(action==WSOCK_CREATE)return sockets.create(pid,request.type);
    if(action==WSOCK_POLL)return sockets.poll(pid,(SocketPoll*)request.buffer,request.count);
    auto* d=sockets.find(pid,request.descriptor);if(!d)return WSOCK_BAD_FD;
    switch(action){
        case WSOCK_BIND:return sockets.bind(*d,request.address,request.port);
        case WSOCK_CONNECT:return sockets.connect(*d,request.address,request.port);
        case WSOCK_LISTEN:return sockets.listen(*d,request.count);
        case WSOCK_ACCEPT:{int64_t result=sockets.accept(*d,request);if(result>=0)net::copy((void*)buffer,&request,sizeof(request));return result;}
        case WSOCK_SEND:return sockets.send(*d,request.address,request.port,(const uint8_t*)request.buffer,request.length);
        case WSOCK_RECV:{int result=sockets.receive(*d,(uint8_t*)request.buffer,request.length,request);
            // A stream read opens receive-window space and queues an ACK.
            // Send it promptly even if the worker entered its idle sleep
            // after advertising a full window. Both wired and Wi-Fi sockets
            // use this worker and otherwise wait for the watchdog timer.
            if(result>0&&d->type==WSOCK_STREAM)wake_service();
            if(result>=0)net::copy((void*)buffer,&request,sizeof(request));return result;}
        case WSOCK_SHUTDOWN:return sockets.shutdown(*d,request.how);
        case WSOCK_CLOSE:sockets.close(*d);return 0;
        case WSOCK_INFO:{SocketInfo info=sockets.info(*d);net::copy((void*)request.buffer,&info,sizeof(info));return 0;}
    }return WSOCK_INVALID;
}
__attribute__((noinline)) static int64_t udp_control(uint64_t action,uint64_t buffer,uint64_t bytes){
    if(bytes!=sizeof(NetworkDatagram)||!user_range(buffer,bytes,action!=NET_UDP_SEND&&action!=NET_UDP_CLOSE))return -1;
    struct Header {uint32_t handle,address;uint16_t port,length;uint32_t reserved;} request;
    net::copy(&request,(void*)buffer,sizeof(request));
    if(request.reserved||request.length>NET_UDP_MAX)return -1;
    IrqSpinGuard guard(lock);uint32_t pid=(uint32_t)g_current_task->pid;
    if(profile_saving)return -2;
    auto& output=*(NetworkDatagram*)buffer;
    if(action==NET_UDP_OPEN){
        if(request.address||request.length||(request.port&&(request.port<1024||request.port>=61000)))return -1;
        uint32_t handle=services.udp.open(pid,request.port);if(!handle)return -2;
        output.handle=handle;output.port=services.udp.find(pid,handle)->port;return 0;
    }
    if(!services.udp.find(pid,request.handle))return -2;
    if(action==NET_UDP_CLOSE)return services.close_udp(pid,request.handle)?0:-2;
    if(action==NET_UDP_RECV)return services.udp.receive(pid,request.handle,output);
    if(!link)return -4;
    return services.send_udp(pid,request.handle,request.address,request.port,(const uint8_t*)buffer+16,request.length)?0:-1;
}
__attribute__((noinline)) static int64_t profile_control(uint64_t action,uint64_t buffer,uint64_t bytes){
    if(bytes!=sizeof(NetworkProfile)||!user_range(buffer,bytes,action==NET_PROFILE_GET))return -1;
    if(action==NET_PROFILE_GET){NetworkProfile output;{IrqSpinGuard guard(lock);output=profile_snapshot();}net::copy((void*)buffer,&output,sizeof(output));return 0;}
    NetworkProfile candidate;net::copy(&candidate,(void*)buffer,sizeof(candidate));if(!net::valid_profile(candidate))return -1;
    {IrqSpinGuard guard(lock);
        if(!profile_loaded||profile_saving||recovery.requested||recovery.busy||recovery.suspended||(ready&&stack.active())||(owner&&owner!=(uint32_t)g_current_task->pid))return -2;
        profile_saving=true;
    }
    // Reserve configuration while storage may sleep; never hold the NIC's IRQ
    // lock across filesystem I/O. Save failure leaves the live profile intact.
    char encoded[192];unsigned length=net::format_profile(candidate,encoded,sizeof(encoded));bool saved=false;
    {storage_guard storage;saved=length&&vfs_mkdir_p("/etc")==0&&vfs_replace(profile_path,encoded,length)==0;}
    IrqSpinGuard guard(lock);profile_saving=false;if(!saved)return -5;
    profile=saved_profile=candidate;profile_saved=true;profile_invalid=profile_override=false;apply_profile();return 0;
}
__attribute__((noinline)) static int64_t control(uint64_t action,uint64_t buffer,uint64_t bytes){
    if(!g_current_task)return -1;
    if(action==NET_WIFI_STATUS){
        if(bytes!=sizeof(NetworkWifiStatus)||!user_range(buffer,bytes,true))return -1;
        NetworkWifiStatus state;net::copy(&state,(void*)buffer,sizeof(state));int status=wifi::public_status(state,nullptr,g_current_task->pid);
        if(!status)net::copy((void*)buffer,&state,sizeof(state));return status;
    }
    if(action==NET_WIFI_DISCONNECT){if(buffer||bytes)return -1;return wifi::disconnect();}
    if(action==NET_INTERFACE_SELECT){
        if(bytes!=sizeof(NetworkInterfaceRequest)||!user_range(buffer,bytes,false))return -1;
        NetworkInterfaceRequest request;net::copy(&request,(void*)buffer,sizeof(request));
        if(request.version!=1||request.interface_id>1||request.reserved[0]||request.reserved[1])return -1;
        if(request.interface_id==NET_INTERFACE_WIFI){
            uint8_t mac[6];{IrqSpinGuard guard(wifi::boot_lock);if(!wifi::requested_connection||!wifi::connected||!wifi::session.confirmed||!wifi::data_pipe.ready)return -3;net::copy(mac,wifi::session.local_address,6);}
            IrqSpinGuard guard(lock);return wireless_selected?0:wireless_link(true,mac)?0:-2;
        }
        wifi::disconnect();return wireless_link(false,nullptr)?0:-2;
    }
    if(action==NET_WIFI_FIRMWARE||action==NET_WIFI_NVM){if(buffer||bytes)return -1;return wifi::request_firmware(action==NET_WIFI_NVM);}
    if(action==NET_WIFI_CONNECT){
        if(bytes!=sizeof(NetworkWifiConnectRequest)||!user_range(buffer,bytes,false))return -1;
        NetworkWifiConnectRequest request;net::copy(&request,(void*)buffer,sizeof(request));
        if(request.version!=1||request.country[0]!='C'||request.country[1]!='A'||request.reserved[0]||request.reserved[1]||
           request.flags>NET_WIFI_CONNECT_SAVED)return -1;
        bool saved=request.flags==NET_WIFI_CONNECT_SAVED;
        if(bool(request.generation)!=bool(request.flags&&!saved))return -1;
        return wifi::request_firmware(true,true,true,(uint32_t)g_current_task->pid,true,true,true,true,true,request.generation,request.flags==NET_WIFI_CONNECT_AUTO,saved);
    }
    if(action==NET_WIFI_RUNTIME||action==NET_WIFI_SCAN||action==NET_WIFI_SURVEY||action==NET_WIFI_ASSOCIATE||action==NET_WIFI_HANDSHAKE||action==NET_WIFI_NETWORK_TRIAL){
        if(bytes!=sizeof(NetworkWifiRuntimeRequest)||!user_range(buffer,bytes,false))return -1;
        NetworkWifiRuntimeRequest request;net::copy(&request,(void*)buffer,sizeof(request));
        if(request.version!=NET_WIFI_RUNTIME_VERSION||request.country[0]!='C'||request.country[1]!='A'||request.reserved[0]||request.reserved[1])return -1;
        return wifi::request_firmware(true,true,action!=NET_WIFI_RUNTIME,(uint32_t)g_current_task->pid,action==NET_WIFI_SURVEY,action==NET_WIFI_ASSOCIATE,action==NET_WIFI_HANDSHAKE,action==NET_WIFI_NETWORK_TRIAL,action==NET_WIFI_CONNECT);
    }
    if(action>=NET_WIFI_DATA_INFO&&action<=NET_WIFI_ETH_SEND){
        unsigned size=action==NET_WIFI_DATA_INFO?sizeof(NetworkWifiDataInfo):sizeof(NetworkWifiData);
        bool output=action==NET_WIFI_DATA_INFO||action==NET_WIFI_ETH_GET||action==NET_WIFI_AIR_GET;
        if(bytes!=size||!user_range(buffer,bytes,output))return -1;
        auto result=wifi::data_control((uint32_t)g_current_task->pid,action,(void*)buffer);
        if(!result&&action==NET_WIFI_ETH_SEND&&wireless_selected)wake_service();
        return result;
    }
    if(action==NET_WIFI_HANDSHAKE_DONE){if(buffer||bytes)return -1;return wifi::session_control((uint32_t)g_current_task->pid,action,nullptr);}
    if(action==NET_WIFI_SESSION_GET||action==NET_WIFI_EAPOL_RECV||action==NET_WIFI_EAPOL_SEND){
        unsigned size=action==NET_WIFI_SESSION_GET?sizeof(NetworkWifiSessionInfo):sizeof(NetworkWifiEapol);
        if(bytes!=size||!user_range(buffer,bytes,action!=NET_WIFI_EAPOL_SEND))return -1;
        return wifi::session_control((uint32_t)g_current_task->pid,action,(void*)buffer);
    }
    if(action==NET_WIFI_CHOOSE){
        if(bytes!=sizeof(NetworkWifiSelection)||!user_range(buffer,bytes,false))return -1;
        NetworkWifiSelection request;net::copy(&request,(void*)buffer,sizeof(request));return wifi::choose_target((uint32_t)g_current_task->pid,request);
    }
    if(action==NET_WIFI_STOP){if(buffer||bytes)return -1;return wifi::stop_association((uint32_t)g_current_task->pid);}
    if(action==NET_WIFI_LINKED_ROW){
        if(strcmp(g_current_task->executable,"/bin/settings.wiz")||
           bytes!=sizeof(NetworkWifiScanQuery)||!user_range(buffer,bytes,true))return -1;
        NetworkWifiScanQuery q;net::copy(&q,(void*)buffer,sizeof(q));
        if(q.version!=NET_WIFI_SCAN_VERSION||q.reserved)return -1;
        {IrqSpinGuard guard(wifi::boot_lock);
            if(!wifi::connected||wifi::stop_requested||wifi::session.generation!=q.generation||
               q.index>=wifi::linked_rows.count)return -6;
            q.count=wifi::linked_rows.count;q.state=NET_WIFI_SCAN_READY;
            q.entry=wifi::linked_rows.rows[q.index];
            for(auto& byte:q.entry.bssid)byte=0;
        }
        net::copy((void*)buffer,&q,sizeof(q));return 0;
    }
    if(action==NET_WIFI_SCAN_GET){
        if(bytes!=sizeof(NetworkWifiScanQuery)||!user_range(buffer,bytes,true))return -1;
        NetworkWifiScanQuery query;net::copy(&query,(void*)buffer,sizeof(query));
        int64_t result=wifi::scan_results((uint32_t)g_current_task->pid,query);
        if(result==0)net::copy((void*)buffer,&query,sizeof(query));return result;
    }
    if(action==NET_RUNTIME_GET){
        if(bytes!=sizeof(NetworkRuntimeInfo)||!user_range(buffer,bytes,true))return -1;
        uint32_t version;net::copy(&version,(void*)buffer,4);if(version!=NET_RUNTIME_VERSION)return -1;
        NetworkRuntimeInfo info;{IrqSpinGuard guard(lock);info=runtime;info.recoveries=recovery.successes;info.recovery_failures=recovery.failures;
            info.flags=(recovery.suspended?NET_RUNTIME_SUSPENDED:0)|((recovery.requested||recovery.busy)?NET_RUNTIME_RECOVERING:0)|(hardware_failed?NET_RUNTIME_FAILED:0);
            if(wireless_selected){info.interrupt_mode=NET_IRQ_POLL;info.vector=0;info.flags=0;}
        }net::copy((void*)buffer,&info,sizeof(info));return 0;
    }
    if(action==NET_RESET){
        if(buffer||bytes)return -1;IrqSpinGuard guard(lock);if(!ready)return -3;
        if(wireless_selected)return profile_saving?-2:wifi::reconnect();
        if(profile_saving||recovery.busy||recovery.suspended||recovery.requested||stack.active())return -2;
        ++runtime.reset_requests;recovery.request();wake_service();return 0;
    }
    if(action==NET_ADAPTER_GET){
        if(bytes!=sizeof(NetworkAdapterInfo)||!user_range(buffer,bytes,true))return -1;
        uint32_t version;net::copy(&version,(void*)buffer,4);if(version!=NET_ADAPTER_VERSION)return -1;
        NetworkAdapterInfo info;{IrqSpinGuard guard(lock);
            if(wireless_selected){info={};info.version=NET_ADAPTER_VERSION;info.backend=NET_BACKEND_IWL8265;info.state=NET_ADAPTER_READY;}
            else if(backend==NET_BACKEND_RTL8139){info={};info.version=NET_ADAPTER_VERSION;info.backend=backend;
                info.state=recovery.busy?NET_ADAPTER_PROBING:hardware_failed?NET_ADAPTER_FAILED:NET_ADAPTER_READY;info.error=legacy_error;}
            else info=rtl8168_driver::snapshot();
        }net::copy((void*)buffer,&info,sizeof(info));return 0;
    }
    if(action==NET_DEVICE_GET){
        if(bytes!=sizeof(NetworkDeviceQuery)||!user_range(buffer,bytes,true))return -1;
        NetworkDeviceQuery query{};net::copy(&query,(void*)buffer,8);if(query.version!=NET_DEVICE_VERSION)return -1;
        {IrqSpinGuard guard(lock);inventory.query(query);}net::copy((void*)buffer,&query,sizeof(query));return query.index<query.count?1:0;
    }
    if(action==NET_PROFILE_GET||action==NET_PROFILE_SAVE)return profile_control(action,buffer,bytes);
    if(action==NET_INFO){
        if(bytes!=sizeof(NetworkInfo)||!user_range(buffer,bytes,true))return -1;
        NetworkInfo info{};{IrqSpinGuard guard(lock);
            info.available=ready;info.link=link;info.address=stack.address;info.mask=stack.mask;info.gateway=stack.gateway;
            info.state=stack.state;info.operation=stack.operation;info.error=stack.error;
            info.received_bytes=stack.received;info.elapsed_ms=stack.elapsed;
            info.rx_packets=stack.rx_packets;info.tx_packets=stack.tx_packets;info.dropped=stack.dropped;
            net::copy(info.mac,stack.mac,6);
        }net::copy((void*)buffer,&info,sizeof(info));return 0;
    }
    if(action==NET_DETAILS){
        if(bytes!=sizeof(NetworkDetails)||!user_range(buffer,bytes,true))return -1;
        NetworkDetails details;{IrqSpinGuard guard(lock);details=services.details();}net::copy((void*)buffer,&details,sizeof(details));return 0;
    }
    if(action==NET_CANCEL){IrqSpinGuard guard(lock);if(owner&&owner!=(uint32_t)g_current_task->pid)return -2;stack.cancel();services.cancel_kind(2);owner=0;return 0;}
    if(!ready)return -3;
    if(!wireless_selected&&hardware_failed&&recovery.exhausted&&action!=NET_READ)return -3;
    if(!wireless_selected&&(recovery.requested||recovery.busy||recovery.suspended||hardware_failed)&&action!=NET_READ)return -2;
    if(action==NET_DHCP||action==NET_CONFIG||action==NET_PING||action==NET_TCP||action==NET_RESOLVE||action==NET_UDP_SEND)wake_service();
    if(action>=NET_UDP_OPEN&&action<=NET_UDP_CLOSE)return udp_control(action,buffer,bytes);
    if(action==NET_DHCP){
        if(buffer||bytes)return -1;IrqSpinGuard guard(lock);if(profile_saving||stack.active()||(owner&&owner!=(uint32_t)g_current_task->pid))return -2;
        services.enable_dhcp(g_tick_count);if(!wireless_selected){profile.automatic=1;profile_override=false;}sockets.tick(g_tick_count);owner=0;return 0;
    }
    if(action==NET_READ){
        if(!bytes||bytes>NET_RESPONSE_MAX||!user_range(buffer,bytes,true))return -1;
        IrqSpinGuard guard(lock);if(owner!=(uint32_t)g_current_task->pid||stack.active())return -2;
        if(bytes<stack.received)return -1;net::copy((void*)buffer,stack.response,stack.received);return stack.received;
    }
    if(action!=NET_CONFIG&&action!=NET_PING&&action!=NET_TCP&&action!=NET_RESOLVE&&action!=NET_DNS_SERVER)return -1;
    if(bytes!=sizeof(NetworkRequest)||!user_range(buffer,bytes,false))return -1;
    NetworkRequest request;net::copy(&request,(void*)buffer,sizeof(request));if(request.reserved)return -1;
    IrqSpinGuard guard(lock);
    if(profile_saving||stack.active()||(owner&&owner!=(uint32_t)g_current_task->pid))return -2;
    if(wireless_selected&&(action==NET_CONFIG||action==NET_DNS_SERVER))return -2;
    if(action==NET_CONFIG){bool ok=services.configure(request.address,request.mask,request.gateway);
        if(ok){owner=0;profile={NET_PROFILE_VERSION,0,request.address,request.mask,request.gateway,0,0};profile_override=false;sockets.tick(g_tick_count);}return ok?0:-1;}
    if(action==NET_DNS_SERVER){bool ok=services.set_dns(request.destination);if(ok){profile.dns_server=request.destination;profile_override=profile.automatic;}return ok?0:-1;}
    if(!link)return -4;
    bool ok=action==NET_RESOLVE?services.resolve(request,g_tick_count):stack.start((uint32_t)action,request,g_tick_count);
    if(!ok)return -1;owner=(uint32_t)g_current_task->pid;return 0;
}
}
#endif
