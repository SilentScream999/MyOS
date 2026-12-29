#pragma once
#include "amd_ivrs.h"

namespace nvidia::dma {
// These eight scratch mappings are used only during the single boot survey.
// Slot 0 is UC control MMIO, slot 1 is the DTE, 2..7 cache one page per level.
class Reader {
    static constexpr uint64_t window=PCI_MMIO_VA_BASE+4096;
    uint64_t mapped[8]{};
    unsigned budget=256;
    static bool ram(uint64_t page) {
        auto* m=efi_map_req.response;
        if (!m || !m->memmap || m->desc_size<40 || m->desc_size%8 ||
            m->memmap_size>0x100000 || m->memmap_size%m->desc_size) return false;
        for (uint64_t i=0;i<m->memmap_size;i+=m->desc_size) {
            const auto* d=(const uint64_t*)((const uint8_t*)m->memmap+i);
            const unsigned type=uint32_t(d[0]);
            if (page<d[1] || ((page-d[1])>>12)>=d[3]) continue;
            // EFI loader/boot/runtime data, conventional RAM or ACPI NVS
            // with write-back support. Never follow pointers into MMIO.
            return (d[4]&8) && (type==2 || type==4 || type==6 || type==7 || type==10);
        }
        return false;
    }
    bool load(unsigned slot,uint64_t addr,uint64_t& value) {
        uint64_t page=addr&~4095ULL;
        if (slot>=8 || (addr&7) || page<0x100000 || page>=(1ULL<<52)) return false;
        const uint64_t va=window+slot*4096;
        if (mapped[slot]!=page) {
            if (!budget || (slot && !ram(page))) return false;
            --budget;
            map_page(va,page,NX | (slot ? 0 : CACHE_DISABLE|WRITE_THROUGH));
            mapped[slot]=page;
        }
        value=*reinterpret_cast<const volatile uint64_t*>(va+(addr&4095));
        return true;
    }
public:
    Reader()=default;
    Reader(const Reader&)=delete;
    ~Reader() {
        for (unsigned i=0;i<8;++i) if (mapped[i]) unmap_page(window+i*4096);
    }
    bool reg(uint64_t addr,uint64_t& v) { return load(0,addr,v) && v!=UINT64_MAX; }
    bool operator()(unsigned level,uint64_t addr,uint64_t& v) { return load(1+level,addr,v); }
};

struct DirectPath {
    uint64_t ecam, iommu;
    uint8_t start;
};
static DirectPath direct;
static void inspect(volatile MCFGHeader* mcfg,unsigned count) {
    direct={};
    using namespace amd_ivrs;
    if (!fw::retained_valid() || gb203_count!=1) return;
    print((char*)"NVIDIA Phase 5B.1: read-only AMD DMA survey");
    auto log=[](const char* label,uint64_t v){gpu_log_hex(label,v);};
    const auto& m=fw::session.map;
    const fw::Span spans[]={m.fmc,m.loader,m.image,m.radix,m.block};
    unsigned host_pages=0;
    for (auto span: spans) {
        for (uint64_t off=0;off<span.bytes;off+=4096) {
            uint64_t resolved=0,pa=span.base+off;
            if (pa>UINT64_MAX-HHDM || !try_virt_to_phys(HHDM+pa,&resolved) || resolved!=pa) {
                print((char*)"NVIDIA Phase 5B.1 CPU page translation mismatch");
                fw::session.owner=fw::Ownership::quarantined;
                return;
            }
            ++host_pages;
        }
    }
    log("NVIDIA Phase 5B.1 CPU mappings verified (pages):",host_pages);
    const auto seg=gb203_segment,rid=gb203_requester;
    log("AMD IVRS GPU segment:requester:",(uint32_t(seg)<<16)|rid);
    auto* table=find_acpi_table("IVRS");
    if (!table || find_acpi_table("IVRS",1) || find_acpi_table("DMAR")) {
        print((char*)"AMD IVRS unavailable or conflicting remapping tables"); return;
    }
    Route r{};
    auto result=resolve((const uint8_t*)table,table->length,seg,rid,r);
    if (result!=Result::found) {
        const char* reason=result==Result::malformed ? "AMD IVRS malformed or checksum failed" :
            result==Result::unsupported ? "AMD IVRS unsupported block or entry" :
            result==Result::ambiguous ? "AMD IVRS conflicting GPU scopes" : "AMD IVRS no GPU scope";
        print((char*)reason); return;
    }
    log("AMD IVHD type:",r.format);
    log("AMD IOMMU segment:device ID:",(uint32_t(seg)<<16)|r.unit);
    log("AMD effective DMA requester:",r.requester);
    log("AMD IOMMU MMIO base:",r.mmio);
    log("AMD IVMD matching memory rule:",r.memory_rule);
    const bool rules_ok=memory_ranges((const uint8_t*)table,table->length,seg,rid,
        [&](uint8_t flags,uint64_t base,uint64_t size) {
            log("AMD IVMD flags (unity=1 read=2 write=4 exclusion=8):",flags);
            log("AMD IVMD start:",base);
            log("AMD IVMD bytes:",size);
            if ((flags&0xf0) || !(flags&9)) return false;
            for (auto s:spans)
                if (base<s.base+s.bytes && s.base<base+size) return false;
            return true;
        });
    if (!rules_ok) print((char*)"AMD IVMD invalid, unsupported or overlaps firmware; launch blocked");
    // ECAM mappings in kernel.cpp use one virtual slot per segment. Multiple
    // disjoint ranges in the same slot could have overwritten one another.
    unsigned found=0,start=0,end=0;
    for (unsigned i=0;i<count;++i) {
        auto& e=mcfg->entries[i];
        if (e.pci_segment_group!=seg) continue;
        ++found; start=e.start_bus; end=e.end_bus;
    }
    auto covers=[&](unsigned id){return (id>>8)>=start && (id>>8)<=end;};
    if (found!=1 || !covers(rid) || !covers(r.unit)) {
        print((char*)"AMD IOMMU ECAM range uncertain"); return;
    }
    auto read=[&](uint16_t id,unsigned off) {
        return pci_cfg_read32(PCI_ECAM_VA_BASE+uint64_t(seg)*PCI_ECAM_SEG_STRIDE,
                              start,id>>8,(id>>3)&31,id&7,off);
    };
    if (read(rid,0)!=gb203_pci_id) {
        print((char*)"AMD IVRS GPU identity changed"); return;
    }
    const uint32_t cmd=read(rid,4);
    if (cmd==UINT32_MAX) { print((char*)"NVIDIA PCI command unavailable"); return; }
    log("NVIDIA PCI bus master enabled:",(cmd>>2)&1);
    log("AMD IOMMU PCI capability offset:",r.cap);
    uint32_t cap=0,low=0,high=0;
    const bool matched=pci_matches(r,[&](unsigned off) {
        uint32_t value=read(r.unit,off);
        if (off==r.cap) cap=value;
        if (off==unsigned(r.cap)+4) low=value;
        if (off==unsigned(r.cap)+8) high=value;
        return value;
    });
    log("AMD IOMMU PCI capability header:",cap);
    if ((cap&0x700ff)!=0x3000f) {
        print((char*)"AMD IOMMU device or capability mismatch; skipped MMIO"); return;
    }
    log("AMD IOMMU PCI base register:",(uint64_t(high)<<32)|low);
    if (!(low&1)) {
        print((char*)"AMD IOMMU MMIO window disabled; translation state unknown"); return;
    }
    if (!matched) {
        print((char*)"AMD IOMMU PCI and IVRS bases differ; skipped MMIO"); return;
    }
    Reader io;
    uint64_t ctl=0,dt=0,dte=0,root=0;
    if (!io.reg(r.mmio+0x18,ctl)) { print((char*)"AMD IOMMU control unavailable"); return; }
    log("AMD IOMMU Control:",ctl);
    log("AMD IOMMU IommuEn:",ctl&1);
    if (!(ctl&1)) {
        print((char*)"AMD IOMMU disabled; direct addresses remain untested");
    } else {
        if (!io.reg(r.mmio,dt) || !dte_address(ctl,dt,r.requester,dte)) {
            print((char*)"AMD device table segmented, missing or outside supported bounds"); return;
        }
        if (!io(0,dte,root) || root==UINT64_MAX) {
            print((char*)"AMD GPU device entry unavailable in validated RAM"); return;
        }
        log("AMD GPU DTE valid, translation valid (bits 0,1):",root&3);
        log("AMD GPU DTE host mode:",(root>>9)&7);
        log("AMD GPU DTE read/write (bits 0,1):",(root>>61)&3);
        if (r.memory_rule || (ctl&(1ULL<<40))) {
            print((char*)"AMD memory rules require additional interpretation"); return;
        }
    }
    if (ctl&1) {
        for (unsigned i=0;i<5;++i) {
            for (uint64_t off=0;off<spans[i].bytes;off+=4096) {
                auto access=walk(root,spans[i].base+off,io);
                if (access!=Access::identity) {
                    log("AMD stopped in span (FMC=0 loader=1 RM=2 radix=3 boot=4):",i);
                    log("AMD first unconfirmed page offset:",off);
                    print((char*)(access==Access::denied ? "AMD mapping missing or lacks read/write" :
                                  access==Access::remapped ? "AMD mapping points elsewhere" :
                                  "AMD mapping unknown or unsupported"));
                    return;
                }
            }
        }
    }
    uint64_t last;
    if (!io.reg(r.mmio+0x18,last) || last!=ctl ||
        ((ctl&1) && (!io.reg(r.mmio,last) || last!=dt || !io(0,dte,last) || last!=root))) {
        print((char*)"AMD IOMMU configuration changed during survey"); return;
    }
    log((ctl&1) ? "AMD host identity pages observed:" : "AMD direct candidate pages:",host_pages);
    if (rules_ok && !(ctl&1) && !(ctl&(1ULL<<40)) && rid==r.requester &&
        !(cmd&4) && (cmd&2))
        direct={PCI_ECAM_VA_BASE+uint64_t(seg)*PCI_ECAM_SEG_STRIDE,r.mmio,uint8_t(start)};
    print((char*)"NVIDIA Phase 5B.1 survey complete; no device DMA test or GSP launch");
}
}
