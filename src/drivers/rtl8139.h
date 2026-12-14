#ifndef WYZAR_RTL8139_H
#define WYZAR_RTL8139_H
#include "../net/stack.h"
#include "../net/services.h"
#include "../core/irq_spinlock.h"
// Legacy C-mode DMA layout; the fifth page holds the last two TX buffers.
// Register reference: QEMU v9.2.0 hw/net/rtl8139.c and Realtek 8139PG.
namespace ethernet {
static net::Stack stack;
static net::Services services;
static RecursiveSpinLock lock;
static uint16_t io;
static uint64_t dma;
static unsigned rx_offset,tx_slot;
static bool ready,link;
static uint32_t owner;
static uint8_t packet[1514];
static uint8_t r8(unsigned reg){uint8_t v;uint16_t port=io+reg;__asm__ volatile("inb %1,%0":"=a"(v):"Nd"(port):"memory");return v;}
static uint16_t r16(unsigned reg){uint16_t v,port=io+reg;__asm__ volatile("inw %1,%0":"=a"(v):"Nd"(port):"memory");return v;}
static uint32_t r32(unsigned reg){uint32_t v;uint16_t port=io+reg;__asm__ volatile("inl %1,%0":"=a"(v):"Nd"(port):"memory");return v;}
static void w8(unsigned reg,uint8_t v){uint16_t port=io+reg;__asm__ volatile("outb %0,%1"::"a"(v),"Nd"(port):"memory");}
static void w16(unsigned reg,uint16_t v){uint16_t port=io+reg;__asm__ volatile("outw %0,%1"::"a"(v),"Nd"(port):"memory");}
static void w32(unsigned reg,uint32_t v){uint16_t port=io+reg;__asm__ volatile("outl %0,%1"::"a"(v),"Nd"(port):"memory");}
static bool transmit(void*,const uint8_t* data,unsigned length){
    if(!ready||!link||length>1514||length<14)return false;
    unsigned slot=tx_slot;
    if(!(r32(0x10+slot*4)&0x2000))return false;
    auto* target=(uint8_t*)(HHDM+dma+12288+slot*2048);
    unsigned padded=length<60?60:length;net::copy(target,data,length);
    for(unsigned i=length;i<padded;++i)target[i]=0;
    __asm__ volatile("mfence":::"memory");
    w32(0x10+slot*4,(32u<<16)|padded);tx_slot=(slot+1)%4;return true;
}
static void discover(uint64_t base,uint8_t start,uint8_t bus,uint8_t dev,uint8_t fn,uint32_t id){
    if(ready||id!=0x813910ec)return;
    uint32_t bar=pci_cfg_read32(base,start,bus,dev,fn,0x10);
    if(!(bar&1)||(bar&~3u)<0x100||(bar&~3u)>0xff00){print((char*)"Network: RTL8139 has no usable I/O BAR");return;}
    io=(uint16_t)(bar&~3u);
    uint16_t command=pci_cfg_read16(base,start,bus,dev,fn,4);
    pci_cfg_write16(base,start,bus,dev,fn,4,command|0x405); // I/O + bus master; mask INTx.
    w16(0x3c,0);w8(0x52,0);w8(0x37,0x10);
    unsigned reset=0;for(;reset<100000;++reset)if(!(r8(0x37)&0x10))break;
    if(reset==100000){print((char*)"Network: RTL8139 reset timed out");pci_cfg_write16(base,start,bus,dev,fn,4,command);return;}
    dma=alloc_phys_pages(5);
    if(!dma||dma>0x100000000ull-5*4096){
        if(dma)free_phys_pages(dma,5);dma=0;pci_cfg_write16(base,start,bus,dev,fn,4,command);
        print((char*)"Network: RTL8139 needs DMA below 4 GiB");return;
    }
    for(unsigned i=0;i<6;++i)stack.mac[i]=r8(i);
    stack.send=transmit;
    w32(0x30,(uint32_t)dma);for(unsigned i=0;i<4;++i)w32(0x20+4*i,(uint32_t)(dma+12288+2048*i));
    w8(0x37,0x0c);w32(0x40,(3u<<24)|(6u<<8));
    // 8 KiB ring with a 1.5 KiB tail for non-wrapping packet DMA, broadcast + own MAC.
    w32(0x44,(7u<<13)|(7u<<8)|(1u<<7)|0x0a);
    w16(0x38,0xfff0);w16(0x3e,0xffff);ready=true;link=(r16(0x64)&4)!=0;
    uint32_t seed,high;__asm__ volatile("rdtsc":"=a"(seed),"=d"(high));
    services.initialize(stack,seed^high^((uint32_t)stack.mac[4]<<8)^stack.mac[5]);
    services.enable_dhcp(g_tick_count);services.link_event(link,g_tick_count);
    print((char*)"Network: RTL8139 ready (polling, automatic DHCP)");
}
static void poll(){
    link=(r16(0x64)&4)!=0;
    services.link_event(link,g_tick_count);
    if(!link)return;
    if(r16(0x3e)&0x50){
        // Discard the overrun ring; never parse potentially overwritten frames.
        ++stack.dropped;w8(0x37,4);rx_offset=0;w32(0x30,(uint32_t)dma);
        w8(0x37,12);w32(0x44,(7u<<13)|(7u<<8)|(1u<<7)|0x0a);w16(0x38,0xfff0);
    }
    for(unsigned budget=0;budget<16&&!(r8(0x37)&1);++budget){
        __asm__ volatile("lfence":::"memory");
        auto* data=(volatile uint8_t*)(HHDM+dma+rx_offset);
        unsigned status=data[0]|data[1]<<8,length=data[2]|data[3]<<8;
        if(length==0xfff0)break; // DMA publication not complete yet.
        if(length<18||length>1518||!(status&1)||(status&0x3e)){
            ++stack.dropped;w8(0x37,4);rx_offset=0;w8(0x37,12);
            w32(0x44,(7u<<13)|(7u<<8)|(1u<<7)|0x0a);w16(0x38,0xfff0);break;
        }
        for(unsigned i=0;i<length-4;++i)packet[i]=data[4+i];
        rx_offset=(rx_offset+length+4+3)&~3u;rx_offset%=8192;
        w16(0x38,(uint16_t)(rx_offset-16));
        stack.receive(packet,length-4,g_tick_count);
    }
    w16(0x3e,0xffff);services.tick(g_tick_count);stack.tick(g_tick_count);
}
static void service(){
    for(;;){bool active=false;{
        IrqSpinGuard guard(lock);poll();active=services.fast();
        auto alive=[](uint32_t pid){Task* t=g_task_list;
            if(t)do{if(t->pid==pid&&t->state!=TaskState::DEAD)return true;t=t->next;}while(t&&t!=g_task_list);return false;};
        // A dead client cannot pin the single experimental request slot.
        if(owner&&!alive(owner)){stack.cancel();services.cancel_kind(2);owner=0;}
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
__attribute__((noinline)) static int64_t udp_control(uint64_t action,uint64_t buffer,uint64_t bytes){
    if(bytes!=sizeof(NetworkDatagram)||!user_range(buffer,bytes,action!=NET_UDP_SEND&&action!=NET_UDP_CLOSE))return -1;
    struct Header {uint32_t handle,address;uint16_t port,length;uint32_t reserved;} request;
    net::copy(&request,(void*)buffer,sizeof(request));
    if(request.reserved||request.length>NET_UDP_MAX)return -1;
    IrqSpinGuard guard(lock);uint32_t pid=(uint32_t)g_current_task->pid;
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
__attribute__((noinline)) static int64_t control(uint64_t action,uint64_t buffer,uint64_t bytes){
    if(!g_current_task)return -1;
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
        if(buffer||bytes)return -1;IrqSpinGuard guard(lock);if(stack.active()||(owner&&owner!=(uint32_t)g_current_task->pid))return -2;
        services.enable_dhcp(g_tick_count);owner=0;return 0;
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
    if(stack.active()||(owner&&owner!=(uint32_t)g_current_task->pid))return -2;
    if(action==NET_CONFIG){bool ok=services.configure(request.address,request.mask,request.gateway);if(ok)owner=0;return ok?0:-1;}
    if(action==NET_DNS_SERVER)return services.set_dns(request.destination)?0:-1;
    if(!link)return -4;
    bool ok=action==NET_RESOLVE?services.resolve(request,g_tick_count):stack.start((uint32_t)action,request,g_tick_count);
    if(!ok)return -1;owner=(uint32_t)g_current_task->pid;return 0;
}
}
#endif
