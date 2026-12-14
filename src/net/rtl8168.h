#ifndef WYZAR_RTL8168_CORE_H
#define WYZAR_RTL8168_CORE_H
#include <stdint.h>
#include "../core/network_abi.h"

// RTL8168GU (XID 509): register facts checked against Linux v6.12 r8169
// and FreeBSD 14.2 re(4). This implements ordinary Ethernet without offloads.
// Io supplies MMIO, bounded delays and DMA publication/acquisition barriers.
namespace net::rtl8168 {
constexpr uint32_t own=1u<<31,end=1u<<30,first=1u<<29,last=1u<<28;
constexpr unsigned rx_count=128,tx_count=32,buffer_bytes=2048;
constexpr unsigned rx_ring=0,tx_ring=4096,rx_data=8192,tx_data=rx_data+rx_count*buffer_bytes;
constexpr unsigned dma_bytes=tx_data+tx_count*buffer_bytes,dma_pages=dma_bytes/4096;
struct Descriptor {volatile uint32_t status,options;volatile uint64_t address;};
static_assert(sizeof(Descriptor)==16&&dma_bytes%4096==0&&rx_count*sizeof(Descriptor)<=4096);
enum Error : uint32_t {ok,mmio_unavailable,unsupported_xid,reset_timeout,fifo_timeout,
    eri_timeout,ephy_timeout,phy_timeout,dma_unavailable,pci_configuration,invalid_mac,device_lost};

struct Bar {uint64_t address=0;unsigned index=0;};
inline bool memory_bar(const uint32_t* bars,Bar& result){
    for(unsigned i=0;i<6;++i){uint32_t low=bars[i];if(!low||low==0xffffffffu||(low&1))continue;
        unsigned type=(low>>1)&3;if(type!=0&&type!=2)continue;
        uint64_t address=low&~15u;
        if(type==2){if(i==5)return false;address|=(uint64_t)bars[++i]<<32;}
        if(!address||(address&255)||address>0x000ffffffffff000ull)continue;
        result={address,type==2?i-1:i};return true;
    }return false;
}
inline unsigned mac_version(uint32_t config){return config!=0xffffffffu&&((config>>20)&0x7cf)==0x509?42:0;}

template<class Io> struct Controller {
    Io& io;
    Descriptor *rx=nullptr,*tx=nullptr;uint8_t* memory=nullptr;uint64_t physical=0;
    unsigned rx_index=0,tx_index=0;bool ready=false,dma_exposed=false,fault=false;
    uint32_t error=ok,xid=0,phy_id=0,timeouts=0,resets=0;
    uint64_t rx_errors=0,tx_errors=0;
    uint8_t mac[6]{};
    constexpr explicit Controller(Io& access):io(access){}
    void clear(){rx=tx=nullptr;memory=nullptr;physical=0;rx_index=tx_index=0;ready=dma_exposed=fault=false;
        error=ok;xid=phy_id=timeouts=resets=0;rx_errors=tx_errors=0;for(auto& byte:mac)byte=0;}
    bool fail(Error reason){error=reason;return false;}
    template<class Read> bool wait(Read read,uint32_t mask,uint32_t value,unsigned attempts,unsigned delay,Error reason){
        for(unsigned i=0;i<attempts;++i){uint32_t result=read();
            if(result!=0xffffffffu&&(result&mask)==value)return true;io.delay_us(delay);
        }++timeouts;return fail(reason);
    }
    bool identify(){
        uint32_t config=io.r32(0x40);xid=(config>>20)&0xfcf;
        if(config==0xffffffffu)return fail(mmio_unavailable);
        return mac_version(config)?true:fail(unsupported_xid);
    }
    bool eri_read(unsigned address,uint32_t& value){
        io.w32(0x74,0xf000u|address);
        if(!wait([&]{return io.r32(0x74);},own,own,100,100,eri_timeout))return false;
        value=io.r32(0x70);return true;
    }
    bool eri_write(unsigned address,uint32_t value,unsigned lanes=15){
        io.w32(0x70,value);io.w32(0x74,own|(lanes<<12)|address);
        return wait([&]{return io.r32(0x74);},own,0,100,100,eri_timeout);
    }
    bool eri_change(unsigned address,uint32_t clear,uint32_t set){uint32_t value;
        return eri_read(address,value)&&eri_write(address,(value&~clear)|set);
    }
    uint16_t mac_read(unsigned address){io.w32(0xb0,address<<15);return (uint16_t)io.r32(0xb0);}
    void mac_write(unsigned address,uint16_t value){io.w32(0xb0,own|(address<<15)|value);}
    void mac_change(unsigned address,uint16_t clear,uint16_t set){mac_write(address,(mac_read(address)&~clear)|set);}
    bool phy_read(unsigned address,uint16_t& value){
        io.w32(0xb8,address<<15);
        if(!wait([&]{return io.r32(0xb8);},own,own,10,25,phy_timeout))return false;
        value=(uint16_t)io.r32(0xb8);return true;
    }
    bool phy_write(unsigned address,uint16_t value){
        io.w32(0xb8,own|(address<<15)|value);
        return wait([&]{return io.r32(0xb8);},own,0,10,25,phy_timeout);
    }
    bool phy_change(unsigned address,uint16_t clear,uint16_t set){uint16_t value;
        return phy_read(address,value)&&phy_write(address,(value&~clear)|set);
    }
    bool ephy_change(unsigned reg,uint16_t clear,uint16_t set){
        io.w32(0x80,reg<<16);
        if(!wait([&]{return io.r32(0x80);},own,own,100,10,ephy_timeout))return false;
        uint16_t value=((uint16_t)io.r32(0x80)&~clear)|set;
        io.w32(0x80,own|(reg<<16)|value);
        if(!wait([&]{return io.r32(0x80);},own,0,100,10,ephy_timeout))return false;
        io.delay_us(10);return true;
    }
    bool reset(){
        io.w16(0x3c,0);io.w8(0x37,0x10);++resets;
        return wait([&]{return (uint32_t)io.r8(0x37);},0x10,0,100,100,reset_timeout);
    }
    bool prepare(){
        // Leave firmware's out-of-band mode and hand its shared FIFO to the MAC.
        io.w16(0x3c,0);io.w16(0x3e,0xffff);
        io.w32(0x44,0xcf00); // 128-byte RX, multiple fetch, early RX off; no accept bits.
        io.w32(0xf0,io.r32(0xf0)|(1u<<19));io.delay_us(2000);
        if(!wait([&]{return io.r32(0x40);},1u<<11,1u<<11,42,100,fifo_timeout)||
           !wait([&]{return (uint32_t)io.r8(0xd3);},0x30,0x30,42,100,fifo_timeout))return false;
        io.w8(0x37,io.r8(0x37)&~12u);io.delay_us(1000);
        io.w8(0xd3,io.r8(0xd3)&~0x80u);
        mac_change(0xe8de,1u<<14,0);
        if(!wait([&]{return (uint32_t)io.r8(0xd3);},2,2,42,100,fifo_timeout))return false;
        mac_change(0xe8de,0,1u<<15);
        if(!wait([&]{return (uint32_t)io.r8(0xd3);},2,2,42,100,fifo_timeout)||!reset())return false;
        uint32_t low,high;if(!eri_read(0xe0,low)||!eri_read(0xe4,high))return false;
        for(unsigned i=0;i<6;++i)mac[i]=i<4?(uint8_t)(low>>(i*8)):(uint8_t)(high>>((i-4)*8));
        unsigned any=0;for(unsigned i=0;i<6;++i)any|=mac[i];
        if(!any||(mac[0]&1)){any=0;for(unsigned i=0;i<6;++i){mac[i]=io.r8(i);any|=mac[i];}}
        if(!any||(mac[0]&1))return fail(invalid_mac);
        return true;
    }
    bool configure_phy(){
        // PHY OCP addresses use standard register base a400; extended pages
        // map directly. Autonegotiation may complete after boot, without waiting.
        io.w8(0x6f,io.r8(0x6f)|0xc0);
        if(!phy_write(0xa400,0x8000))return false;
        for(unsigned i=0;i<600;++i){uint16_t control;
            if(!phy_read(0xa400,control))return false;
            if(!(control&0x8000)){
                uint16_t high,low,advertise,gigabit;
                if(!phy_read(0xa404,high)||!phy_read(0xa406,low))return false;
                phy_id=((uint32_t)high<<16)|low;if(!phy_id||phy_id==0xffffffffu)return fail(phy_timeout);
                // Disable autonomous low-power/EEE negotiation in this polling stage.
                if(!phy_change(0xa430,4,0)||!phy_change(0xa432,0,16)||
                   !phy_write(0xa41a,7)||!phy_write(0xa41c,0x3c)||
                   !phy_write(0xa41a,0x4007)||!phy_write(0xa41c,0)||
                   !phy_read(0xa408,advertise)||!phy_read(0xa412,gigabit))return false;
                // Advertise 10/100 half/full and 1000 full; no pause or forced master.
                if(!phy_write(0xa408,(advertise&~0x0fffu)|0x01e1)||
                   !phy_write(0xa412,(gigabit&~0x1f00u)|0x0200)||!phy_write(0xa400,0x1200))return false;
                return true;
            }io.delay_us(1000);
        }++timeouts;return fail(phy_timeout);
    }
    bool configure_mac(){
        // Configuration lock must be restored by start() on every exit.
        io.w8(0x50,0xc0);io.w8(0x53,io.r8(0x53)&~0x80u);io.w8(0x56,io.r8(0x56)&~1u);
        io.w8(0x54,io.r8(0x54)&~2u);
        io.w32(4,(uint32_t)mac[4]|((uint32_t)mac[5]<<8));(void)io.r8(0x37);
        io.w32(0,(uint32_t)mac[0]|((uint32_t)mac[1]<<8)|((uint32_t)mac[2]<<16)|((uint32_t)mac[3]<<24));
        io.w16(0xe0,io.r16(0xe0)&0x2000u); // No VLAN stripping, checksum or LSO offload.
        io.w16(0xe2,0);io.w8(0xec,0x27);
        if(!eri_write(0xc8,0x00080002)||!eri_write(0xe8,0x00100006)||
           !eri_write(0xcc,0x38,1)||!eri_write(0xd0,0x48,1)||
           !eri_change(0xdc,1,0)||!eri_change(0xdc,0,1)||
           !eri_write(0x2f8,0x1d8f,3)||!eri_write(0xc0,0,3)||!eri_write(0xb8,0,3)||
           !eri_change(0x2fc,6,1)||!eri_change(0x1b0,0x1003,0))return false;
        io.w8(0x1b,io.r8(0x1b)&~7u);
        io.w32(0xf0,io.r32(0xf0)&~(1u<<19));
        // GU EPHY revision tuning. Each indexed transaction has a finite timeout.
        if(!ephy_change(0x00,0x0008,0)||!ephy_change(0x0c,0x3ff0,0x0820)||
           !ephy_change(0x19,0xffff,0x7c00)||!ephy_change(0x1e,0xffff,0x20eb)||
           !ephy_change(0x0d,0xffff,0x1666)||!ephy_change(0x00,0xffff,0x10a3)||
           !ephy_change(0x06,0xffff,0xf050)||!ephy_change(0x04,0,0x0010)||
           !ephy_change(0x1d,0x4000,0))return false;
        return configure_phy();
    }
    bool bind(uint8_t* bytes,uint64_t address){
        if(!bytes||!address||(address&4095)||address>0x100000000ull-dma_bytes)return fail(dma_unavailable);
        memory=bytes;physical=address;rx=(Descriptor*)(bytes+rx_ring);tx=(Descriptor*)(bytes+tx_ring);
        for(unsigned i=0;i<dma_bytes;++i)bytes[i]=0;
        for(unsigned i=0;i<rx_count;++i){rx[i].address=address+rx_data+i*buffer_bytes;
            rx[i].status=own|(i==rx_count-1?end:0)|buffer_bytes;}
        for(unsigned i=0;i<tx_count;++i){tx[i].address=address+tx_data+i*buffer_bytes;tx[i].status=i==tx_count-1?end:0;}
        io.publish();rx_index=tx_index=0;return true;
    }
    bool start(){
        if(!memory||!physical)return fail(dma_unavailable);
        bool configured=configure_mac();io.w8(0x50,0);
        if(!configured)return false;
        io.w8(0x50,0xc0);io.w16(0xda,buffer_bytes);
        dma_exposed=true;
        io.w32(0x24,(physical+tx_ring)>>32);io.w32(0x20,(uint32_t)(physical+tx_ring));
        io.w32(0xe8,(physical+rx_ring)>>32);io.w32(0xe4,(uint32_t)(physical+rx_ring));
        io.w32(0x2c,0);io.w32(0x28,0);
        io.w32(8,0);io.w32(12,0);io.w32(0x40,0x03000780);io.w32(0x44,0xcf0a);
        io.w8(0x50,0);io.publish();(void)io.r8(0x37);io.w8(0x37,12);
        if((io.r8(0x37)&12)!=12)return fail(device_lost);
        io.w16(0x3c,0);io.w16(0x3e,0xffff);ready=true;error=ok;return true;
    }
    bool link_up()const{return ready&&!fault&&(io.r8(0x6c)&2)&&io.r8(0x6c)!=255;}
    bool stop(){
        ready=false;io.w16(0x3c,0);io.w8(0x37,0);
        return wait([&]{return (uint32_t)io.r8(0x37);},12,0,100,10,reset_timeout);
    }
    template<class Enable> bool restart(Enable enable_dma){
        uint8_t expected[6];for(unsigned i=0;i<6;++i)expected[i]=mac[i];
        ready=false;fault=false;error=ok;
        if(!memory||!physical)return fail(dma_unavailable);
        // Bus mastering is disabled by the caller. A completed reset must prove
        // the old descriptor engine stopped before any pinned buffer is reused.
        if(!reset()||!identify()||!prepare()){for(unsigned i=0;i<6;++i)mac[i]=expected[i];return false;}
        for(unsigned i=0;i<6;++i)if(mac[i]!=expected[i]){for(unsigned n=0;n<6;++n)mac[n]=expected[n];return fail(invalid_mac);}
        if(!bind(memory,physical))return false;
        enable_dma();return start();
    }
    unsigned speed()const{uint8_t value=io.r8(0x6c);return value&0x10?1000:value&8?100:value&4?10:0;}
    bool pending()const{return ready&&!fault&&!(rx[rx_index].status&own);}
    bool send(const uint8_t* bytes,unsigned length){
        if(!ready||fault||!bytes||length<14||length>1514||!link_up())return false;
        Descriptor& d=tx[tx_index];if(d.status&own)return false;io.acquire();
        uint8_t* target=memory+tx_data+tx_index*buffer_bytes;unsigned padded=length<60?60:length;
        for(unsigned i=0;i<padded;++i)target[i]=i<length?bytes[i]:0;
        d.options=0;io.publish();d.status=own|first|last|(tx_index==tx_count-1?end:0)|padded;
        io.publish();io.w8(0x38,0x40);tx_index=(tx_index+1)%tx_count;return true;
    }
    template<class Receive> void poll(uint8_t* packet,Receive receive){
        if(!ready||fault)return;
        uint16_t events=io.r16(0x3e);
        if(events==0xffff||(events&0x8000)){fault=true;error=device_lost;io.w16(0x3c,0);io.w8(0x37,0);return;}
        if(events&8)++tx_errors;if(events&0x52)++rx_errors;
        for(unsigned budget=0;budget<64;++budget){Descriptor& d=rx[rx_index];uint32_t status=d.status;if(status&own)break;io.acquire();
            unsigned length=status&0x3fff;
            bool valid=(status&(first|last))==(first|last)&&!(status&0x00780000u)&&length>=18&&length<=1518;
            if(valid)for(unsigned i=0;i<length-4;++i)packet[i]=memory[rx_data+rx_index*buffer_bytes+i];
            else ++rx_errors;
            d.options=0;io.publish();d.status=own|(rx_index==rx_count-1?end:0)|buffer_bytes;io.publish();
            rx_index=(rx_index+1)%rx_count;if(valid)receive(packet,length-4);
        }io.w16(0x3e,events);
        // Pending TX survives a cable disconnect; kick again once carrier returns.
        if(link_up()&&(events&0x20))io.w8(0x38,0x40);
    }
};
}
#endif
