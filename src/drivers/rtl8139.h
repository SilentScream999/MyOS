#ifndef WYZAR_RTL8139_H
#define WYZAR_RTL8139_H
#include "../net/stack.h"
#include "../net/services.h"
#include "../net/sockets.h"
#include "../net/profile.h"
#include "../net/device_inventory.h"
#include "../core/irq_spinlock.h"
#include "rtl8168.h"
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
static unsigned backend=NET_BACKEND_NONE;
static uint32_t owner;
static NetworkProfile profile=net::default_profile(),saved_profile=net::default_profile();
static bool profile_loaded,profile_saved,profile_invalid,profile_persistent,profile_saving,profile_override;
static constexpr const char* profile_path="/etc/network.cfg";
static uint8_t packet[1514];
static void apply_profile(){
    if(!ready)return;
    if(profile.automatic)services.enable_dhcp(g_tick_count);
    else{services.configure(profile.address,profile.mask,profile.gateway);services.dns_server=profile.dns_server;}
    sockets.tick(g_tick_count);owner=0;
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
    if(!ready||!link||length>1514||length<14)return false;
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
    stack.send=transmit;
    uint32_t seed,high;__asm__ volatile("rdtsc":"=a"(seed),"=d"(high));
    services.initialize(stack,seed^high^((uint32_t)stack.mac[4]<<8)^stack.mac[5]);
    sockets.initialize(services,seed^high^0x8139c0de);
    services.link_event(link,g_tick_count);if(profile_loaded)apply_profile();
}
static void discover(uint64_t base,uint16_t segment,uint8_t start,uint8_t bus,uint8_t dev,uint8_t fn,uint32_t id){
    int entry=inventory.capture(segment,bus,dev,fn,[&](unsigned reg){return pci_cfg_read32(base,start,bus,dev,fn,(uint16_t)reg);});
    if(entry>=0&&id==0x816810ec&&inventory.devices[entry].subclass==0&&!ready){
        if(rtl8168_driver::discover(base,start,bus,dev,fn,inventory.devices[entry])){
            backend=NET_BACKEND_RTL8168;net::copy(stack.mac,rtl8168_driver::controller.mac,6);
            ready=true;link=rtl8168_driver::controller.link_up();inventory.devices[entry].flags|=NET_DEVICE_ACTIVE;start_services();
        }return;
    }
    if(id!=0x813910ec||((pci_cfg_read32(base,start,bus,dev,fn,8)>>16)&255)!=0)return;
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
    backend=NET_BACKEND_RTL8139;start_services();
    print((char*)"Network: RTL8139 ready (polling)");
}
static void poll(){
    if(backend==NET_BACKEND_RTL8168){
        auto& device=rtl8168_driver::controller;
        link=device.link_up();services.link_event(link,g_tick_count);
        uint64_t errors=device.rx_errors;
        rtl8168_driver::poll(packet,[](const uint8_t* bytes,unsigned length){stack.receive(bytes,length,g_tick_count);});
        stack.dropped+=device.rx_errors-errors;
        link=device.link_up();services.link_event(link,g_tick_count);
        if(link){services.tick(g_tick_count);stack.tick(g_tick_count);}return;
    }
    link=(r16(0x64)&4)!=0;
    services.link_event(link,g_tick_count);
    if(!link)return;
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
static void service(){
    for(;;){bool active=false;{
        IrqSpinGuard guard(lock);poll();sockets.tick(g_tick_count);
        bool pending=backend==NET_BACKEND_RTL8168?rtl8168_driver::controller.pending():!(r8(0x37)&1);
        active=services.fast()||sockets.tcp.fast()||(link&&pending);
        auto alive=[](uint32_t pid){Task* t=g_task_list;
            if(t)do{if(t->pid==pid&&t->state!=TaskState::DEAD)return true;t=t->next;}while(t&&t!=g_task_list);return false;};
        // A dead client cannot pin the single experimental request slot.
        if(owner&&!alive(owner)){stack.cancel();services.cancel_kind(2);owner=0;}
        sockets.reap(alive);
        for(auto& endpoint:services.udp.endpoints){
            if(endpoint.owner&&!alive(endpoint.owner))services.close_udp(endpoint.owner,endpoint.handle);
        }
    }task_sleep_ms(active?10:100);}
}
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
    if(profile_saving&&(action==WSOCK_BIND||action==WSOCK_CONNECT||action==WSOCK_LISTEN||action==WSOCK_SEND))return WSOCK_AGAIN;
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
        if(!profile_loaded||profile_saving||(ready&&stack.active())||(owner&&owner!=(uint32_t)g_current_task->pid))return -2;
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
    if(action==NET_ADAPTER_GET){
        if(bytes!=sizeof(NetworkAdapterInfo)||!user_range(buffer,bytes,true))return -1;
        uint32_t version;net::copy(&version,(void*)buffer,4);if(version!=NET_ADAPTER_VERSION)return -1;
        NetworkAdapterInfo info;{IrqSpinGuard guard(lock);
            if(backend==NET_BACKEND_RTL8139){info={};info.version=NET_ADAPTER_VERSION;info.backend=backend;info.state=NET_ADAPTER_READY;}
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
    if(action>=NET_UDP_OPEN&&action<=NET_UDP_CLOSE)return udp_control(action,buffer,bytes);
    if(action==NET_DHCP){
        if(buffer||bytes)return -1;IrqSpinGuard guard(lock);if(profile_saving||stack.active()||(owner&&owner!=(uint32_t)g_current_task->pid))return -2;
        services.enable_dhcp(g_tick_count);profile.automatic=1;profile_override=false;sockets.tick(g_tick_count);owner=0;return 0;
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
    if(action==NET_CONFIG){bool ok=services.configure(request.address,request.mask,request.gateway);
        if(ok){owner=0;profile={NET_PROFILE_VERSION,0,request.address,request.mask,request.gateway,0,0};profile_override=false;sockets.tick(g_tick_count);}return ok?0:-1;}
    if(action==NET_DNS_SERVER){bool ok=services.set_dns(request.destination);if(ok){profile.dns_server=request.destination;profile_override=profile.automatic;}return ok?0:-1;}
    if(!link)return -4;
    bool ok=action==NET_RESOLVE?services.resolve(request,g_tick_count):stack.start((uint32_t)action,request,g_tick_count);
    if(!ok)return -1;owner=(uint32_t)g_current_task->pid;return 0;
}
}
#endif
