#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "../src/drivers/gb203_fsp.h"

using namespace nvidia;
using namespace nvidia::fsp;
struct Mock {
    unsigned limit=5000;
    bool expired() const { return waits>=limit; }
    void checkpoint(const char*) {}
    void progress(const char*,unsigned) {}
    uint16_t pci=3;
    unsigned commands=0,written=0,reads=0,waits=0;
    bool master_fail=false,restore_fail=false,busy=false,started=false,received=false;
    uint32_t response[5]={0xc0000000,0x1510de7e,0,0x14,0};
    uint32_t size=16,initial=0xbadf4100,mailbox=0,status=0x80;
    uint32_t payload[217]{};
    void command(uint16_t v) {
        ++commands;
        if (v==7 && master_fail) return;
        if (v==3 && restore_fail) return;
        pci=v;
    }
    uint16_t command() const { return pci; }
    void delay(){ ++waits; }
    uint32_t read(unsigned reg) {
        switch (reg) {
            case 0xad00bc:return 0xff;
            case hwcfg:return !started ? initial : 1;
            case tx_head:case rx_head:return 0;
            case tx_tail:return busy ? 4 : 0;
            case rx_tail:return started ? size : 0;
            case data:assert(reads<5);return response[reads++];
            case mail0:return mailbox;
            case mail1:return 0;
            case cpu:return status;
            default:assert(false);return 0;
        }
    }
    void write(unsigned reg,uint32_t v) {
        assert(pci==7);
        switch (reg) {
        case port:assert(v==(started ? 1u<<25 : 1u<<24));break;
        case data:assert(!started && written<217);payload[written++]=v;break;
        case tx_tail:assert(written==217 && v==864);break;
        case tx_head:assert(!v && !started);started=true;break;
        case rx_tail:assert(reads==5 && !v);break;
        case rx_head:assert(reads==5 && !v);received=true;break;
        default:assert(false);
        }
    }
};

int main() {
    fw::BootMap map{{0x100010000ULL,0x31000},{0x120000,0x31000},
        {0x4000000,fw::pages*4096},{0x9000000,fw::tables*4096},{0x200000000ULL,sizeof(fw::BootBlock)}};
    fw::Layout l{};
    uint8_t hash[48],key[97],sig[96];
    std::memset(hash,0xab,48); std::memset(key,0xbc,97); std::memset(sig,0xcd,96);
    l.hash={hash,48};l.key={key,97};l.signature={sig,96};l.fmc.size=0x30a48;
    Packet p{};
    assert(build(p,map,l));
    auto raw=reinterpret_cast<const uint8_t*>(&p);
    assert(p.words[0]==0xc0000000 && p.words[1]==0x1410de7e && p.words[2]==0x035c0002);
    assert(p.words[3]==0x10000 && p.words[4]==1 && p.words[8]==0x1c00000 && p.words[10]==0x100000);
    assert(!std::memcmp(raw+44,hash,48) && !std::memcmp(raw+92,key,97) && !std::memcmp(raw+476,sig,96));
    assert(p.words[215]==4096 && p.words[216]==2);
    for (unsigned i=189;i<476;++i) assert(!raw[i]);
    for (unsigned i=572;i<860;++i) assert(!raw[i]);
    l.key.size=96;assert(!build(p,map,l));
    Mock io;
    assert(ready(io,io.command()));
    io.busy=true;
    assert(!ready(io,io.command()));
    io.busy=false;
    assert(!ready(io,7) && !io.commands && !io.written && !io.started);
    bool called=false;
    auto result=run(io,p,[&]{ assert(io.pci==7 && io.received); called=true; });
    assert(called);
    assert(result.result==Result::active && result.submitted && result.restored);
    assert(io.received && io.pci==3 && io.commands==2 && !std::memcmp(io.payload,&p,sizeof p));
    auto check=[&](Mock m,Result want) {
        auto r=run(m,p,[]{assert(false);});
        assert(r.result==want);
        if (want==Result::not_ready) assert(!m.commands && !m.written);
        else assert(r.restored && m.commands==2 && m.pci==3);
        assert(m.waits<=5000);
    };
    io={};io.initial=1;check(io,Result::not_ready);
    io={};io.busy=true;check(io,Result::not_ready);
    io={};io.pci=7;check(io,Result::not_ready);
    io={};io.master_fail=true;check(io,Result::master_failed);
    io={};io.size=0;check(io,Result::reply_timeout);
    io={};io.size=0;io.limit=5;
    assert(run(io,p).restored && io.pci==3 && io.waits==5);
    io={};io.size=20;check(io,Result::reply_size);
    io={};io.size=UINT32_MAX;check(io,Result::read_error);
    io={};io.response[3]=1;check(io,Result::reply_header);
    io={};io.response[4]=5;check(io,Result::rejected);
    io={};io.mailbox=0x123;check(io,Result::mailbox_error);
    io={};io.mailbox=0xbadf4101;check(io,Result::startup_timeout);
    io={};io.status=0x90;check(io,Result::startup_timeout);
    io={};io.restore_fail=true;assert(!run(io,p).restored);
    std::puts("Phase 5C packet, transport, mailbox, timeout and PCI restore tests passed");
}
