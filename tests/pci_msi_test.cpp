#include <array>
#include <cassert>
#include <cstdio>
#include <vector>
#include "src/arch/pci_msi.h"
#include "src/net/recovery.h"
struct Config {
    std::array<uint32_t,64> words{};std::vector<unsigned> writes;bool refuse=false;
    Config(){words[1]=16u<<16;words[0x34/4]=0x50;words[0x50/4]=5;}
    uint32_t r32(unsigned at){assert(!(at&3)&&at<=252);return words[at/4];}
    uint16_t r16(unsigned at){assert(!(at&1)&&at<=254);return words[at/4]>>((at&2)*8);}
    void w32(unsigned at,uint32_t value){assert(!(at&3)&&at<=252);writes.push_back(at);if(!refuse)words[at/4]=value;}
    void w16(unsigned at,uint16_t value){assert(!(at&1)&&at<=254);writes.push_back(at);if(!refuse){unsigned shift=(at&2)*8;words[at/4]=(words[at/4]&~(65535u<<shift))|((uint32_t)value<<shift);}}
};
int main(){
    for(unsigned flags:{0u,128u,256u,384u}){
        Config c;c.words[0x50/4]|=(flags|0x7f)<<16;pci_msi::Route route;
        assert(pci_msi::find(c)==0x50&&route.enable(c,0x50,7,80));
        assert(c.r32(0x54)==0xfee07000&&c.r16(0x52)==((flags|0x7f)&~0x71u|1u));
        assert(c.r16((flags&128)?0x5c:0x58)==80);
        if(flags&128)assert(c.r32(0x58)==0);
        if(flags&256)assert(c.r32((flags&128)?0x60:0x5c)==0xfffffffeu);
        assert(c.writes.front()==((flags&256)?((flags&128)?0x60u:0x5cu):0x52u));
        route.disable(c);assert(!(c.r16(0x52)&1)&&!route.active);
    }
    for(unsigned cap:{0u,0x3cu,0x51u,0xf8u,0xfcu}){Config c;pci_msi::Route route;assert(!route.enable(c,cap,0,80)&&c.writes.empty());}
    {Config c;pci_msi::Route route;assert(!route.enable(c,0x50,256,80)&&!route.enable(c,0x50,0,31)&&!route.enable(c,0x50,0,255)&&c.writes.empty());}
    {Config c;c.words[0x50/4]=9|(0x50u<<8);assert(!pci_msi::find(c));}
    {Config c;c.words[0x34/4]=0x51;assert(!pci_msi::find(c));}
    {Config c;c.words[0x34/4]=0xf4;c.words[0xf4/4]=0x1800005;pci_msi::Route route;assert(!route.enable(c,0xf4,0,80)&&c.writes.empty());}
    {Config c;c.refuse=true;pci_msi::Route route;assert(!route.enable(c,0x50,0,80)&&!route.active);}
    {Config c;c.words[0x50/4]|=1u<<16;c.refuse=true;pci_msi::Route route;
        assert(!route.enable(c,0x50,0,80)&&c.writes.size()==1&&c.writes[0]==0x52);}
    net::Recovery r;assert(!r.due(0));r.fault(10);assert(!r.due(1009)&&r.begin(1010)&&r.busy&&!r.begin(1010));
    r.finish(false,1020);assert(r.failures==1&&!r.due(3019)&&r.begin(3020));
    r.finish(false,3030);assert(!r.due(7029)&&r.begin(7030));r.finish(false,7040);
    assert(r.exhausted&&!r.requested&&!r.due(1000000));r.fault(1000000);assert(!r.requested);
    r.request();r.suspended=true;assert(!r.begin(1000000));r.suspended=false;assert(r.begin(1000000));
    r.finish(true,1000001);assert(r.successes==1&&!r.exhausted&&!r.busy&&!r.requested&&r.attempts==0);
    net::InterruptHealth health;for(unsigned i=0;i<7;++i)assert(!health.stray());assert(health.stray());health.claimed();assert(!health.stray());
    assert(!health.watchdog(true,1)&&!health.watchdog(true,1)&&!health.watchdog(false,1)&&!health.watchdog(true,1)&&health.watchdog(true,1));
    assert(!health.watchdog(true,2));
    puts("PASS: PCI MSI 32/64-bit message routing/masking/readback, rejected destinations/vectors/capabilities, bounded capability walking and bounded reset/retry/suspend policy");
}
