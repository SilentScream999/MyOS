#include <array>
#include <cassert>
#include <cstdio>
#include "src/net/iwl8265_probe.h"
using namespace net::iwl8265;
struct Pci {
    std::array<uint16_t,128> words{};unsigned writes=0;bool missing=false,reject_command=false;
    uint16_t r16(unsigned at){assert(!(at&1)&&at<256);return missing?0xffff:words[at/2];}
    uint32_t r32(unsigned at){assert(!(at&3)&&at<256);return r16(at)|((uint32_t)r16(at+2)<<16);}
    void w16(unsigned at,uint16_t value){assert(at==4||at==0x52||at==0x62);++writes;if(at!=4||!reject_command)words[at/2]=value;}
    void seed32(unsigned at,uint32_t value){words[at/2]=value;words[at/2+1]=value>>16;}
    Pci(){seed32(0,0x24fd8086);seed32(8,0x02800088);seed32(0x2c,0x11308086);
        seed32(0x10,0xf2000004);seed32(0x14,0);words[2]=6;words[0x44/2]=0;words[0x52/2]=0x81;words[0x62/2]=0x8000;}
};
struct Io {
    Pci& pci;unsigned maps=0,reads=0,writes=0,gp_writes=0,delayed=0;
    uint32_t iface=0x111,control=radio_enabled,revision=0x230;
    bool no_ownership=false,no_clock=false,sleeping=false,unavailable=false,map_ok=true,disappear=false,stuck_restore=false,vanish_on_restore=false;
    explicit Io(Pci& bus):pci(bus){}
    bool map(uint64_t address){++maps;assert(address==0xf2000000);assert((pci.r16(4)&0x406)==0x402);
        assert(!(pci.r16(0x52)&1)&&!(pci.r16(0x62)&0x8000));return map_ok;}
    uint32_t read(unsigned at){++reads;assert(maps);if(unavailable||pci.missing)return 0xffffffff;
        if(at==hw_if)return iface;
        if(at==hw_rev)return revision;
        if(at==reset)return 0;
        assert(at==gp);
        if(control&init_done){if(!no_clock)control|=clock_ready;if(sleeping)control|=going_to_sleep;}
        return control;
    }
    void write(unsigned at,uint32_t value){++writes;assert(at==hw_if||at==gp);
        assert((pci.r16(4)&0x406)==0x402);assert(value!=0xffffffff);
        if(at==hw_if){iface=no_ownership?value&~nic_ready:value;return;}
        if(stuck_restore&&!(value&init_done))return;
        if(vanish_on_restore&&++gp_writes==3)unavailable=true;
        control=value;
        if(disappear&&(value&init_done))pci.missing=true;
    }
    void delay_us(unsigned value){delayed+=value;assert(delayed<=40054);}
};
static NetworkDevice device(){NetworkDevice d{};d.vendor_id=0x8086;d.device_id=0x24fd;d.subsystem_vendor=0x8086;
    d.subsystem_device=0x1130;d.revision=0x88;d.base_class=2;d.subclass=0x80;d.bars[0]=0xf2000004;
    d.pm_cap=0x40;d.msi_cap=0x50;d.msix_cap=0x60;return d;}
static void restored(Pci& pci,const Pci& original,Io& io){assert(pci.words==original.words);
    assert(!(io.iface&nic_ready)&&!(io.control&(init_done|access_request)));}
int main(){
    {
        Pci pci;auto original=pci;Io io(pci);auto r=probe(device(),pci,io);
        assert(r.found&&r.matched&&r.complete&&r.restored&&r.error==ok&&r.revision==0x230);
        assert(r.changed&&r.csr_read);
        assert((r.control&(clock_ready|radio_enabled|access_request))==(clock_ready|radio_enabled|access_request));
        restored(pci,original,io);assert(io.delayed==4);
    }
    for(unsigned mode=0;mode<14;++mode){
        auto d=device();Pci pci;Io io(pci);
        if(mode==0)d.device_id^=1;
        if(mode==1)d.subsystem_device^=1;
        if(mode==2)d.revision^=1;
        if(mode==3)d.header_type=1;
        if(mode==4)d.flags=NET_DEVICE_CAP_INVALID;
        if(mode==5)d.bars[0]=1;
        if(mode==6)pci.words[0x44/2]=3;
        if(mode==7)pci.seed32(0x10,0xf1000004);
        if(mode==8)pci.seed32(0x2c,0x11318086);
        if(mode==9)d.bars[0]=0xf2000104;
        if(mode==10)d.bars[1]=0x100000;
        if(mode==11)d.base_class=3;
        if(mode==12)d.prog_if=1;
        if(mode==13)d.revision=0x78; // Previous photo transcription must not silently broaden the gate.
        auto original=pci;auto r=probe(d,pci,io);
        assert(!r.complete&&r.error!=ok&&!io.maps&&!io.reads&&!io.writes&&!pci.writes);
        assert(!r.changed&&!r.csr_read);
        assert(pci.words==original.words);
    }
    for(unsigned mode=0;mode<7;++mode){
        Pci pci;Io io(pci);auto original=pci;
        if(mode==0)io.no_ownership=true;
        if(mode==1)io.no_clock=true;
        if(mode==2)io.sleeping=true;
        if(mode==3)io.unavailable=true;
        if(mode==4)io.map_ok=false;
        if(mode==5)pci.reject_command=true;
        if(mode==6)io.stuck_restore=true;
        auto r=probe(device(),pci,io);
        assert(r.error!=ok);
        if(mode==6){assert(r.complete&&!r.restored&&r.error==restore_failed);
            assert((pci.r16(4)&0x404)==0x400&&!(pci.r16(0x52)&1)&&!(pci.r16(0x62)&0x8000));}
        else{assert(!r.complete&&r.restored);restored(pci,original,io);}
        if(mode==0)assert(r.error==ownership_timeout&&io.delayed==50);
        if(mode==1)assert(r.error==clock_timeout&&io.delayed==25002);
        if(mode==1)assert((r.control&init_done)&&!(r.control&clock_ready));
        if(mode==2)assert(r.error==access_timeout&&io.delayed==15004);
        if(mode==3)assert(!io.writes);
        if(mode==4||mode==5)assert(!io.reads&&!io.writes);
    }
    {Pci pci;Io io(pci);pci.words[0x52/2]=pci.words[0x62/2]=0;io.control=0;auto original=pci;
        auto r=probe(device(),pci,io);assert(r.complete&&r.restored&&!(r.control&radio_enabled));restored(pci,original,io);}
    {Pci pci;Io io(pci);io.iface|=nic_ready;io.control|=init_done|access_request;auto original=pci;
        auto r=probe(device(),pci,io);assert(r.complete&&r.restored&&pci.words==original.words);
        assert(io.iface&nic_ready);assert((io.control&(init_done|access_request))==(init_done|access_request));}
    {Pci pci;Io io(pci);io.disappear=true;auto r=probe(device(),pci,io);assert(!r.restored&&r.error==device_lost);}
    {Pci pci;Io io(pci);io.iface|=nic_ready;io.control|=init_done|access_request;io.vanish_on_restore=true;
        auto r=probe(device(),pci,io);assert(r.complete&&!r.restored&&r.error==restore_failed);
        assert((pci.r16(4)&0x404)==0x400&&!(pci.r16(0x52)&1)&&!(pci.r16(0x62)&0x8000));}
    puts("PASS: Intel 8265 exact identity/BAR/D0 gates, bounded wake/access, RF-kill, DMA/IRQ suppression, restoration, timeouts and device loss");
}
