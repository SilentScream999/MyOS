#include <cassert>
#include <cstdio>
#include <vector>
#include <cstring>
#include <string>
#include <sys/mman.h>
#include "../src/drivers/gb203_boot.h"
#include "../src/drivers/amd_ivrs.h"
using namespace amd_ivrs;
using Bytes=std::vector<uint8_t>;
static void put(Bytes& t,unsigned off,uint64_t v,unsigned width=2) {
    for (unsigned i=0;i<width;++i) t.at(off+i)=v>>(8*i);
}
static void seal(Bytes& t) {
    put(t,0,0x53525649,4);
    put(t,4,t.size(),4);
    t[9]=0;
    uint8_t sum=0;
    for (auto c:t) sum+=c;
    t[9]=-sum;
}
static void unit(Bytes& t,uint8_t type,Bytes entries,unsigned seg=0,unsigned id=2) {
    const unsigned off=t.size(),n=type==0x10 ? 24 : 40;
    t.resize(off+n);
    t[off]=type;
    put(t,off+2,n+entries.size());
    put(t,off+4,id);
    put(t,off+6,0x40);
    put(t,off+8,0xfed80000,8);
    put(t,off+16,seg);
    t.insert(t.end(),entries.begin(),entries.end());
    seal(t);
}

// Mock the platform, keeping the actual survey, bounds checks and read-only
// scratch mapping lifetime. No physical devices are accessed by this test.
namespace nvidia {
static unsigned gb203_count=1;
static uint16_t gb203_segment=0,gb203_requester=0x100;
static uint32_t gb203_pci_id=0x2c0210de;
namespace fw {
enum class Ownership { host_owned, quarantined };
struct MockSession { BootMap map; Ownership owner; };
static MockSession session{{{0x100000,4096},{0x200000,4096},{0x300000,4096},
                             {0x400000,4096},{0x500000,4096}},Ownership::host_owned};
static bool retained_valid(){return session.owner==Ownership::host_owned;}
}
}
struct MCFGHeader {
    struct Entry { unsigned pci_segment_group,start_bus,end_bus; } entries[1];
};
static constexpr uint64_t PCI_MMIO_VA_BASE=0x50000000ULL,PCI_ECAM_VA_BASE=0,PCI_ECAM_SEG_STRIDE=0;
static constexpr uint64_t HHDM=0,NX=1,CACHE_DISABLE=2,WRITE_THROUGH=4;
static uint64_t descriptors[]={10,0x800000,0,3,8};
struct Efi { void* memmap; unsigned desc_size,memmap_size; };
static Efi efi{descriptors,40,40};
static struct { Efi* response; } efi_map_req{&efi};
struct Table { uint32_t sig,length; };
static Bytes ivrs(48);
static Table* find_acpi_table(const char* key,int which=0) {
    if (which || std::strcmp(key,"IVRS")) return nullptr;
    return reinterpret_cast<Table*>(ivrs.data());
}
static uint64_t control,entry;
static unsigned maps,unmaps,base_reg=0xfed80001;
static uint32_t pci_cfg_read32(uint64_t,unsigned,unsigned bus,unsigned dev,unsigned fn,unsigned offset){
    if (bus==1) return offset ? 3 : nvidia::gb203_pci_id;
    assert(!bus && !dev && fn==2);
    if (!offset) return 0x14191022;
    if (offset==0x40) return 0x3000f;
    if (offset==0x44) return base_reg;
    assert(offset==0x48);
    return 0;
}
static bool try_virt_to_phys(uint64_t va,uint64_t* pa) { *pa=va; return true; }
static void map_page(uint64_t va,uint64_t pa,uint64_t flags) {
    ++maps;
    auto* slot=reinterpret_cast<uint64_t*>(va);
    assert(va>=PCI_MMIO_VA_BASE && va<PCI_MMIO_VA_BASE+9*4096);
    if (pa==0xfed80000) {
        assert(flags==7);
        slot[0]=0x800002;
        slot[3]=control;
    } else {
        assert(flags==NX && pa==0x802000);
        slot[0]=entry;
    }
}
static void unmap_page(uint64_t) { ++unmaps; }
static std::string last;
static void print(char* s){last=s;}
static void gpu_log_hex(const char*,uint64_t){}
// Use the real reader with a host virtual window.
#include "../src/drivers/gb203_dma.h"

static void survey() {
    void* window=mmap(reinterpret_cast<void*>(PCI_MMIO_VA_BASE),9*4096,PROT_READ|PROT_WRITE,
                      MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(reinterpret_cast<uint64_t>(window)==PCI_MMIO_VA_BASE);
    unit(ivrs,0x11,{3,0,1,0,4,255,1,0});
    MCFGHeader m{{{0,0,255}}};
    auto run=[&](const char* expected,unsigned count) {
        maps=unmaps=0;
        nvidia::dma::inspect(&m,1);
        assert(last.find(expected)!=std::string::npos && maps==count && unmaps==maps);
    };
    base_reg=0xfed80000;
    run("window disabled",0);
    base_reg=0xfed40001;
    run("bases differ",0);
    base_reg=0xfed80001;
    run("survey complete",1);
    control=1;
    entry=rw|3;
    run("survey complete",2);
    entry=3;
    run("lacks read/write",2);
    descriptors[0]=11; // No table reads from EFI MMIO.
    run("unavailable in validated RAM",1);
    control|=1ULL<<34;
    run("segmented",1);
    assert(!munmap(window,9*4096));
}
int main() {
    survey();
    Route r{};
    Bytes t(48);
    auto scan=[&]{return resolve(t.data(),t.size(),0,0x100,r);};
    unit(t,0x10,{1,0,0,0},1);
    assert(scan()==Result::missing);
    unit(t,0x10,{3,0,1,0,4,255,1,0});
    unit(t,0x11,{2,0,1,0});
    unit(t,0x40,{0x47,0,0,0,0,0,0,0,4,0,1,0});
    assert(scan()==Result::found && r.format==0x40 && r.requester==0x100 && r.unit==2);
    for (size_t n=0;n<t.size();++n) assert(resolve(t.data(),n,0,0x100,r)==Result::malformed);
    t[9]++;
    assert(scan()==Result::malformed);
    seal(t);
    assert(scan()==Result::found);
    uint32_t cfg[64]{};
    auto read=[&](unsigned off){assert(off<=252);return cfg[off/4];};
    cfg[0]=0x14191022; cfg[16]=0x3000f; cfg[17]=0xfed80001;
    assert(pci_matches(r,read));
    cfg[17]--;
    assert(!pci_matches(r,read));
    cfg[17]=0xfed40001;
    assert(!pci_matches(r,read));
    cfg[17]=0xfed80001; cfg[16]=0x2000f;
    assert(!pci_matches(r,read));
    unit(t,0x40,{1,0,0,0},0,3);
    assert(scan()==Result::ambiguous);
    t.resize(48);
    unit(t,0x40,{0x43,0,1,0,0,8,0,0,4,0xff,1,0});
    assert(scan()==Result::found && r.requester==8);
    Bytes hid(25); hid[0]=0xf0; hid[21]=3;
    hid.insert(hid.end(),{0x42,0,1,0,0,0x10,2,0});
    t.resize(48); unit(t,0x11,hid);
    assert(scan()==Result::found && r.requester==0x210);
    unsigned pos=t.size(); t.resize(pos+32); t[pos]=0x21;
    put(t,pos+2,32); put(t,pos+4,0x100); seal(t);
    assert(scan()==Result::found && r.memory_rule);
    unsigned visits=0;
    auto visit=[&](uint8_t flags,uint64_t base,uint64_t bytes) {
        ++visits;
        assert(flags==7 && base==0x100000000ULL && bytes==4096);
        return true;
    };
    assert(!memory_ranges(t.data(),t.size(),0,0x100,visit));
    t[pos+1]=7;
    put(t,pos+16,0x100000000ULL,8);put(t,pos+24,4096,8);seal(t);
    assert(memory_ranges(t.data(),t.size(),0,0x100,visit) && visits==1);
    assert(memory_ranges(t.data(),t.size(),1,0x100,visit) && visits==1);
    put(t,pos+16,UINT64_MAX-15,8);seal(t);
    assert(!memory_ranges(t.data(),t.size(),0,0x100,visit));
    for (Bytes bad:std::vector<Bytes>{{3,0,1,0},{4,1,0,0},{3,0,1,0,4,1,0,0},{0xf0,0,0,0},{0x42,1,0,0},{2}}) {
        t.resize(48); unit(t,0x40,bad);
        assert(scan()==Result::malformed);
    }
    uint64_t ptr=0;
    assert(dte_address(1,0x400002,0x100,ptr) && ptr==0x402000);
    assert(!dte_address(1,0x400001,0x100,ptr));
    assert(!dte_address(1|(1ULL<<34),0x400002,0x100,ptr));
    auto never=[](unsigned,uint64_t,uint64_t&){assert(false);return false;};
    assert(walk(rw|3,0x400000,never)==Access::identity);
    assert(walk(rw|1,0x400000,never)==Access::denied);
    assert(walk(3,0x400000,never)==Access::denied);
    assert(walk(0,0x400000,never)==Access::unknown);
    assert(walk(rw|3|(1ULL<<55),0x400000,never)==Access::unknown);
    uint64_t leaf=0x400000|rw|1;
    auto read_pt=[&](unsigned level,uint64_t pa,uint64_t& value){
        if (level==3) {assert(pa==0x100000);value=0x200401|rw;}
        else {assert(level==2 && pa==0x200010);value=leaf;}
        return true;
    };
    const uint64_t root=0x100603|rw;
    assert(walk(root,0x405000,read_pt)==Access::identity);
    leaf^=0x200000;
    assert(walk(root,0x405000,read_pt)==Access::remapped);
    leaf&=~rw;
    assert(walk(root,0x405000,read_pt)==Access::denied);
    leaf=0x200401|rw;
    assert(walk(root,0x405000,read_pt)==Access::unknown);
    std::puts("AMD IVRS scopes, aliases, PCI gates, device table bounds and translation checks passed");
}
