#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#include "src/net/rtl8168.h"
#include "src/net/stack.h"
using namespace net::rtl8168;
struct MockIo {
    std::array<uint8_t,256> registers{};
    std::array<uint32_t,1024> eri{};
    std::array<uint16_t,32768> mac{},phy{};
    std::array<uint16_t,32> ephy{};
    unsigned stuck=0,writes=0,publications=0,acquisitions=0,delays=0,kicks=0;
    bool reset_stuck=false,phy_reset_stuck=false,start_stuck=false,all_ones=false;
    MockIo(){set32(0x40,0x50900800);registers[0xd3]=0x32;registers[0x6c]=0x13;
        registers[0]=0x02;registers[1]=0x17;registers[5]=0x42;eri[0xe0/4]=0x00001702;eri[0xe4/4]=0x4200;
        phy[0xa404/2]=0x001c;phy[0xa406/2]=0xc916;}
    uint8_t r8(unsigned at){return all_ones?255:registers.at(at);}
    uint16_t r16(unsigned at){return all_ones?65535:(uint16_t)(registers.at(at)|registers.at(at+1)<<8);}
    uint32_t r32(unsigned at){if(all_ones)return 0xffffffffu;uint32_t value=0;for(unsigned i=0;i<4;++i)value|=(uint32_t)registers.at(at+i)<<(i*8);return value;}
    void set32(unsigned at,uint32_t value){for(unsigned i=0;i<4;++i)registers.at(at+i)=value>>(i*8);}
    void w8(unsigned at,uint8_t value){++writes;if(at==0x37&&(value&16)&&!reset_stuck)value=0;
        if(at==0x37&&value==12&&start_stuck)value=0;if(at==0x38)++kicks;registers.at(at)=value;}
    void w16(unsigned at,uint16_t value){++writes;if(at==0x3e)value=r16(at)&~value;registers.at(at)=value;registers.at(at+1)=value>>8;}
    void w32(unsigned at,uint32_t value){++writes;
        if(at==0x74){unsigned address=value&0xfff;assert(!(address&3));
            if(value&own){unsigned lanes=(value>>12)&15;uint32_t mask=0;for(unsigned i=0;i<4;++i)if(lanes&(1u<<i))mask|=255u<<(i*8);
                eri.at(address/4)=(eri.at(address/4)&~mask)|(r32(0x70)&mask);
                set32(at,stuck==at?value:value&~own);
            }else{set32(0x70,eri.at(address/4));set32(at,stuck==at?value:value|own);}return;
        }
        if(at==0x80){unsigned reg=(value>>16)&31;
            if(value&own){ephy[reg]=value;set32(at,stuck==at?value:value&~own);}
            else set32(at,stuck==at?value:own|ephy[reg]);return;
        }
        if(at==0xb0){unsigned address=((value>>15)&65535)/2;
            if(value&own){mac.at(address)=value;set32(at,value);}else set32(at,mac.at(address));return;
        }
        if(at==0xb8){unsigned address=((value>>15)&65535)/2;
            if(value&own){phy.at(address)=value;if(address==0xa400/2&&(value&0x8000)&&!phy_reset_stuck)phy.at(address)&=~0x8000u;
                set32(at,stuck==at?value:value&~own);
            }else set32(at,stuck==at?value:own|phy.at(address));return;
        }
        if(at==0x40)value=(r32(at)&0x7cf00000u)|(value&~0x7cf00000u)|0x800;
        set32(at,value);
    }
    void publish(){++publications;}void acquire(){++acquisitions;}void delay_us(unsigned){assert(++delays<10000);}
};
struct Fixture {
    MockIo io;Controller<MockIo> nic{io};
    // Page alignment is a hardware requirement; reserve aligned host storage too.
    struct Free {void operator()(uint8_t* p)const{free(p);}};
    std::unique_ptr<uint8_t,Free> bytes{(uint8_t*)aligned_alloc(4096,dma_bytes)};
    Fixture(){assert(bytes);memset(bytes.get(),0xa5,dma_bytes);}
    void start(){assert(nic.identify()&&nic.prepare()&&nic.bind(bytes.get(),0x200000)&&nic.start());}
};
int main(){
    static_assert(sizeof(NetworkAdapterInfo)==64);
    {uint32_t bars[6]={0xc001,0,0xfe000004,1,0,0};Bar bar;assert(memory_bar(bars,bar)&&bar.index==2&&bar.address==0x1fe000000ull);
        bars[3]=0x100000;assert(!memory_bar(bars,bar));bars[2]=0;bars[3]=0;bars[5]=0x1004;assert(!memory_bar(bars,bar));}
    for(uint32_t xid:{0x4c0u,0x541u,0x5c8u,0u,0xffffffffu}){MockIo io;io.set32(0x40,xid==0xffffffffu?xid:xid<<20);
        Controller<MockIo> nic(io);assert(!nic.identify()&&!io.writes&&!nic.ready);}
    {Fixture f;f.start();assert(f.nic.xid==0x509&&f.nic.mac[0]==2&&f.nic.mac[5]==0x42&&f.nic.phy_id==0x001cc916);
        assert(f.nic.link_up()&&f.nic.speed()==1000&&f.nic.dma_exposed);
        assert(f.io.r16(0x3c)==0&&f.io.r8(0x50)==0&&f.io.r32(0xe4)==0x200000&&f.io.r32(0x20)==0x201000);
        assert(f.io.r32(0x44)==0xcf0a&&f.io.r16(0xda)==2048&&!(f.io.r16(0xe0)&0x60));
        assert(f.io.ephy[0x19]==0x7c00&&f.io.ephy[0x1e]==0x20eb&&f.io.phy[0xa408/2]==0x1e1&&f.io.phy[0xa412/2]==0x200);
        uint8_t frame[1514];for(unsigned i=0;i<sizeof(frame);++i)frame[i]=i;
        assert(!f.nic.send(frame,13)&&!f.nic.send(frame,1515));
        for(unsigned lap=0;lap<4;++lap){
            for(unsigned i=0;i<tx_count;++i){unsigned length=i?1514:14;assert(f.nic.send(frame,length));
                assert(f.nic.tx[i].status==(own|first|last|(i==tx_count-1?end:0)|(i?1514:60)));
                assert(!memcmp(f.bytes.get()+tx_data+i*buffer_bytes,frame,length));
                if(!i)for(unsigned j=14;j<60;++j)assert(f.bytes.get()[tx_data+j]==0);
            }
            unsigned kicks=f.io.kicks;assert(!f.nic.send(frame,60)&&f.io.kicks==kicks); // All buffers still hardware-owned.
            for(unsigned i=0;i<tx_count;++i)f.nic.tx[i].status=f.nic.tx[i].status&~own;
        }
        f.io.registers[0x6c]=0;assert(!f.nic.link_up()&&!f.nic.send(frame,60));f.io.registers[0x6c]=0x13;
        uint8_t packet[1514];unsigned received=0;
        for(unsigned lap=0;lap<3;++lap){
            for(unsigned i=0;i<rx_count;++i){auto* target=f.bytes.get()+rx_data+i*buffer_bytes;
                memcpy(target,frame,sizeof(frame));f.nic.rx[i].status=first|last|(i==rx_count-1?end:0)|1518;
            }
            assert(f.nic.pending());f.nic.poll(packet,[&](const uint8_t* data,unsigned length){assert(length==1514&&!memcmp(data,frame,length));++received;});
            assert(received==lap*128+64&&f.nic.pending()); // Finite per-poll budget.
            f.nic.poll(packet,[&](const uint8_t* data,unsigned length){assert(length==1514&&!memcmp(data,frame,length));++received;});
            assert(!f.nic.pending()&&f.nic.rx_index==0&&received==(lap+1)*128);
            for(unsigned i=0;i<rx_count;++i)assert(f.nic.rx[i].status==(own|(i==rx_count-1?end:0)|2048));
        }
        for(uint32_t status:{first|last|17u,first|last|1519u,first|last|0x200000u|64u,first|64u,last|64u}){
            f.nic.rx[f.nic.rx_index].status=status;unsigned before=received;
            f.nic.poll(packet,[&](const uint8_t*,unsigned){++received;});assert(received==before);
        }assert(f.nic.rx_errors==5);
        // The real IPv4/ARP stack can send a reply from inside the receive callback.
        net::Stack stack;memcpy(stack.mac,f.nic.mac,6);stack.configure(0x0a000202,0xffffff00,0);
        stack.send=[](void* context,const uint8_t* data,unsigned length){return ((Controller<MockIo>*)context)->send(data,length);};stack.context=&f.nic;
        uint8_t arp[60]{};for(unsigned i=0;i<6;++i){arp[i]=255;arp[6+i]=i+2;}
        arp[12]=8;arp[13]=6;arp[15]=1;arp[16]=8;arp[18]=6;arp[19]=4;arp[21]=1;
        memcpy(arp+22,arp+6,6);arp[28]=10;arp[30]=2;arp[31]=1;arp[38]=10;arp[40]=2;arp[41]=2;
        unsigned current=f.nic.rx_index;memcpy(f.bytes.get()+rx_data+current*buffer_bytes,arp,60);f.nic.rx[current].status=first|last|64;
        unsigned kicks=f.io.kicks;f.nic.poll(packet,[&](const uint8_t* data,unsigned length){stack.receive(data,length,100);});
        assert(f.io.kicks==kicks+1&&stack.tx_packets==1);
        f.io.registers[0x3f]=0x80;f.nic.poll(packet,[](const uint8_t*,unsigned){assert(false);});
        assert(f.nic.fault&&!f.nic.link_up()&&!f.nic.send(frame,60)&&f.nic.error==device_lost);
    }
    for(unsigned stuck:{0x74u,0x80u,0xb8u}){Fixture f;f.io.stuck=stuck;
        assert(f.nic.identify());bool success=f.nic.prepare();if(success){assert(f.nic.bind(f.bytes.get(),0x200000));success=f.nic.start();}
        assert(!success&&!f.nic.ready&&!f.nic.dma_exposed&&f.nic.timeouts==1&&f.io.r8(0x50)==0);
    }
    {Fixture f;f.io.reset_stuck=true;assert(f.nic.identify()&&!f.nic.prepare()&&f.nic.error==reset_timeout&&f.nic.timeouts==1);}
    {Fixture f;f.io.registers[0xd3]=0;assert(f.nic.identify()&&!f.nic.prepare()&&f.nic.error==fifo_timeout);}
    {Fixture f;f.io.phy_reset_stuck=true;assert(f.nic.identify()&&f.nic.prepare()&&f.nic.bind(f.bytes.get(),0x200000));
        assert(!f.nic.start()&&f.nic.error==phy_timeout&&!f.nic.dma_exposed&&f.io.r8(0x50)==0);}
    {Fixture f;assert(!f.nic.bind(nullptr,0x200000)&&!f.nic.bind(f.bytes.get(),0x100000000ull)&&!f.nic.bind(f.bytes.get(),0x200001));}
    {Fixture f;f.io.start_stuck=true;assert(f.nic.identify()&&f.nic.prepare()&&f.nic.bind(f.bytes.get(),0x200000));
        assert(!f.nic.start()&&f.nic.error==device_lost&&!f.nic.ready&&f.nic.dma_exposed);}
    {Fixture f;f.start();f.io.all_ones=true;uint8_t packet[1514];
        f.nic.poll(packet,[](const uint8_t*,unsigned){assert(false);});assert(f.nic.fault&&!f.nic.pending()&&!f.nic.link_up());}
    {Fixture f;f.io.eri[0xe0/4]=f.io.eri[0xe4/4]=0;for(unsigned i=0;i<6;++i)f.io.registers[i]=0;
        assert(f.nic.identify()&&!f.nic.prepare()&&f.nic.error==invalid_mac&&!f.nic.dma_exposed);}
    {Fixture f;f.start();auto* memory=f.nic.memory;uint64_t physical=f.nic.physical;assert(f.nic.stop());
        unsigned enabled=0;assert(f.nic.restart([&]{++enabled;assert(f.nic.rx[0].status&own);}));
        assert(enabled==1&&f.nic.ready&&f.nic.memory==memory&&f.nic.physical==physical&&f.nic.dma_exposed);
        f.io.reset_stuck=true;unsigned published=f.io.publications;
        assert(!f.nic.restart([&]{++enabled;})&&enabled==1&&f.nic.dma_exposed&&f.io.publications==published);
    }
    {Fixture f;f.start();unsigned enabled=0;f.io.eri[0xe4/4]=0x4300;
        assert(!f.nic.restart([&]{++enabled;})&&f.nic.error==invalid_mac&&f.nic.mac[5]==0x42&&!enabled);
        f.io.eri[0xe4/4]=0x4200;assert(f.nic.restart([&]{++enabled;})&&enabled==1);
    }
    puts("PASS: RTL8168GU XID/BAR gates, bounded initialization/timeouts, PHY negotiation, DMA layout/ownership, TX padding/backpressure/wrap, bounded RX/wrap/error rejection, stack ARP reply, link and fatal error handling");
}
