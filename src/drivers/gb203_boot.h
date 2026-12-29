#pragma once
#include "gb203_firmware.h"

namespace nvidia::fw {
// Wire layouts from Nouveau rm/r570/nvrm/gsp.h, rm/r535/nvrm/gsp.h.
// Only cold boot fields are populated. ACR owns the framebuffer offsets.
struct Wpr {
    uint64_t magic, revision, radix, image_size, loader, loader_size;
    uint64_t code, data, manifest, signature, signature_size;
    uint64_t reserved_start, non_wpr_offset, non_wpr_size, wpr_start, heap_offset, heap_size;
    uint64_t fw_offset, bin_offset, frts_offset, frts_size, wpr_end, fb_size;
    uint64_t vga_offset, vga_size, boot_count;
    uint8_t partition[32], vf_count, flags, pad[2];
    uint32_t pmu_size;
    uint64_t verified;
};
struct FmcArgs {
    uint32_t regkeys, pad, target, desc_size;
    uint64_t desc, carveout;
    uint32_t carveout_size;
    uint8_t boot_rm, reserved[3];
    uint32_t rm_target, pad2;
    uint64_t libos;
    uint8_t spdm[24];
};
struct Region {
    uint64_t id, address, bytes;
    uint8_t kind, location, pad[6];
};
struct RmArgs {
    uint64_t shared;
    uint32_t count, pad;
    uint64_t command, status;
    uint32_t old_level, flags;
    uint8_t transition, reserved[3];
    uint32_t instance;
    uint8_t dmem_stack, tail[7];
    uint64_t profiler, profiler_size;
};
struct QueueHeader {
    uint32_t version, size, msg_size, count, write, flags, rx_offset, entry_offset, read;
};
static_assert(sizeof(Wpr)==256 && offsetof(Wpr,pmu_size)==244 && offsetof(Wpr,heap_size)==128);
static_assert(sizeof(FmcArgs)==80 && offsetof(FmcArgs,boot_rm)==36 && offsetof(FmcArgs,libos)==48);
static_assert(sizeof(Region)==32 && sizeof(RmArgs)==72 && offsetof(RmArgs,dmem_stack)==48);
static_assert(offsetof(QueueHeader,read)==32 && sizeof(QueueHeader)==36);

constexpr unsigned page_bytes=4096, ring_bytes=0x40000, log_bytes=0x10000;
constexpr unsigned shared_pages=1+2*ring_bytes/page_bytes;
// One allocation for all auxiliary data. Keep the GSP signature on its own
// page since it isn't page aligned in the original ELF.
struct alignas(4096) BootBlock {
    alignas(4096) Wpr wpr;
    alignas(4096) FmcArgs fmc;
    alignas(4096) Region regions[5];
    alignas(4096) RmArgs rm;
    alignas(4096) uint8_t signature[4096];
    uint64_t logs[3][log_bytes/8];
    uint64_t ptes[512];
    struct Ring {
        QueueHeader header;
        uint8_t body[ring_bytes-sizeof(QueueHeader)];
    } command, status;
};
static_assert(sizeof(BootBlock)==182*4096 && offsetof(BootBlock,ptes)==53*4096);
static_assert(offsetof(BootBlock,status)-offsetof(BootBlock,command)==ring_bytes);

struct Span { uint64_t base, bytes; };
struct BootMap {
    Span fmc, loader, image, radix, block;
    bool valid() const {
        const Span ranges[]={fmc,loader,image,radix,block};
        constexpr uint64_t sizes[]={0x31000,0x31000,pages*4096,tables*4096,sizeof(BootBlock)};
        for (unsigned i=0;i<5;++i) {
            auto r=ranges[i];
            if (!r.base || (r.base&4095) || r.bytes!=sizes[i] || r.base>(1ULL<<52)-r.bytes)
                return false;
            for (unsigned j=0;j<i;++j)
                if (r.base<ranges[j].base+ranges[j].bytes && ranges[j].base<r.base+r.bytes)
                    return false;
        }
        return true;
    }
};
constexpr uint64_t tag(const char* s) {
    uint64_t v=0;
    while (*s) v=(v<<8)|uint8_t(*s++);
    return v;
}
constexpr uint64_t log_ids[]={tag("LOGINIT"),tag("LOGINTR"),tag("LOGRM")};

// r570_wpr_libos3_gb20x. Treat the named 170 MiB minimum as MiB for this
// reservation estimate. No VRAM is allocated or written during preparation.
constexpr uint64_t heap_bytes(unsigned mib) {
    const unsigned gib=(mib+1023)/1024;
    const unsigned estimate=22+14+96+(96*gib+1023)/1024;
    return uint64_t(estimate<170 ? 170 : estimate)<<20;
}
constexpr unsigned non_wpr=0x220000, pmu=0x1820000;
constexpr unsigned fsp_reserve=(non_wpr+pmu+0x1fffff)&~0x1fffff;

// BootBlock is freshly zeroed by the PMM. Never set WPR.verified on the host.
static bool prepare(BootBlock& b,const BootMap& m,const Layout& l,unsigned mib) {
    if (!m.valid() || mib<1024 || mib>65536 || l.rm_signature.size!=4096 ||
        !l.rm_signature.p || l.image.size!=m.image.bytes || l.loader.size!=m.loader.bytes)
        return false;
    const uint64_t base=m.block.base;
    auto& w=b.wpr;
    w.magic=0xdc3aae21371a60b3ULL;
    w.revision=1;
    w.radix=m.radix.base;
    w.image_size=l.image.size;
    w.loader=m.loader.base;
    w.loader_size=l.loader.size;
    w.code=l.code;
    w.data=l.data;
    w.manifest=l.manifest;
    w.signature=base+offsetof(BootBlock,signature);
    w.signature_size=l.rm_signature.size;
    for (unsigned i=0;i<4096;++i) b.signature[i]=l.rm_signature.p[i];
    w.non_wpr_size=non_wpr;
    w.heap_size=heap_bytes(mib);
    w.frts_size=0x100000;
    w.vga_size=0x20000;
    w.pmu_size=pmu;
    b.fmc.target=1;
    b.fmc.desc_size=sizeof(Wpr);
    b.fmc.desc=base;
    b.fmc.boot_rm=1;
    b.fmc.rm_target=2;
    b.fmc.libos=base+offsetof(BootBlock,regions);
    for (unsigned i=0;i<3;++i) {
        auto log=base+offsetof(BootBlock,logs)+i*log_bytes;
        b.regions[i]={log_ids[i],log,log_bytes,1,1,{}};
        for (unsigned j=0;j<16;++j) b.logs[i][1+j]=log+j*4096;
    }
    b.regions[3]={tag("RMARGS"),base+offsetof(BootBlock,rm),4096,1,1,{}};
    b.rm.shared=base+offsetof(BootBlock,ptes);
    b.rm.count=shared_pages;
    b.rm.command=4096;
    b.rm.status=4096+ring_bytes;
    b.rm.dmem_stack=1;
    for (unsigned i=0;i<shared_pages;++i) b.ptes[i]=b.rm.shared+i*4096;
    // The reply TX header belongs to firmware and remains zero.
    b.command.header={0,ring_bytes,4096,63,0,1,32,4096,0};
    return true;
}

static bool check_boot(const BootBlock& b,const BootMap& m,const Layout& l,unsigned mib) {
    const auto& w=b.wpr;
    const auto& tx=b.command.header;
    const uint64_t base=m.block.base;
    if (!m.valid() || w.magic!=0xdc3aae21371a60b3ULL || w.revision!=1 || w.verified ||
        w.radix!=m.radix.base || w.loader!=m.loader.base || w.image_size!=l.image.size ||
        w.loader_size!=l.loader.size || w.code!=l.code || w.data!=l.data || w.manifest!=l.manifest ||
        w.signature!=base+4*4096 || w.signature_size!=4096 || w.heap_size!=heap_bytes(mib) ||
        w.non_wpr_size!=non_wpr || w.pmu_size!=pmu || w.frts_size!=0x100000 || w.vga_size!=0x20000 ||
        b.fmc.desc!=base || b.fmc.desc_size!=256 || b.fmc.libos!=base+8192 ||
        b.fmc.target!=1 || b.fmc.rm_target!=2 || b.fmc.boot_rm!=1) return false;
    for (unsigned i=0;i<4096;++i) if (b.signature[i]!=l.rm_signature.p[i]) return false;
    for (unsigned i=0;i<4;++i) {
        const auto& r=b.regions[i];
        if (r.kind!=1 || r.location!=1) return false;
        if (i==3) {
            if (r.id!=tag("RMARGS") || r.address!=base+12288 || r.bytes!=4096) return false;
        } else {
            if (r.id!=log_ids[i] || r.address!=base+20480+i*log_bytes || r.bytes!=log_bytes) return false;
            for (unsigned j=0;j<16;++j) if (b.logs[i][1+j]!=r.address+j*4096) return false;
        }
    }
    if (b.regions[4].id || b.rm.count!=129 || b.rm.dmem_stack!=1 ||
        b.rm.shared!=base+53*4096 || b.rm.command!=4096 || b.rm.status!=0x41000 ||
        tx.version || tx.size!=ring_bytes || tx.msg_size!=4096 || tx.count!=63 ||
        tx.flags!=1 || tx.entry_offset!=4096 || tx.rx_offset!=32 || tx.read || tx.write ||
        b.status.header.read || b.status.header.write) return false;
    for (unsigned i=0;i<shared_pages;++i) if (b.ptes[i]!=b.rm.shared+i*4096) return false;
    return !b.ptes[shared_pages];
}
}
