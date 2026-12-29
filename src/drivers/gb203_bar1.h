#pragma once
#include <stdint.h>

namespace nvidia::bar1 {
// GB203 uses Nouveau vmmgh100.c and NV_MMU_VER3. Limit traversal to
// video-memory directories, a 16 GiB aperture and the known console range.
constexpr uint64_t aperture=1ULL<<34, chunk=65536, console=0x1680000;
constexpr unsigned blocks=console/chunk;
struct Probe {
    unsigned reads=0,levels=0;
    uint64_t path[7]{};
    uint64_t alias=UINT64_MAX;
};
static bool directory(uint64_t raw,uint64_t align,uint64_t limit,uint64_t& addr) {
    addr=raw&~(align-1);
    return (raw&7)==2 && !(raw&(align-1)&~31ULL) &&
           addr>=console && addr<=limit-align;
}
static bool linear(uint64_t raw,uint64_t physical) {
    // Pitched, regular RW, local memory. Reject privileged, RO and high flags.
    return (raw&~0xc8ULL)==(physical|1);
}
template<class Read>
static bool walk(Read& read,uint64_t root,uint64_t limit,Probe& result) {
    if (limit<=console || limit>aperture || root<console || (root&4095) || root>limit-4096)
        return false;
    bool failed=false;
    auto get=[&](uint64_t addr,uint64_t& v) {
        if (failed || result.reads>=18000 || (addr&7) || addr<console || addr>limit-8) {
            failed=true;
            return false;
        }
        ++result.reads;
        failed=!read(addr,v);
        return !failed;
    };
    auto save=[&](uint64_t raw) { if (result.levels<7) result.path[result.levels++]=raw; };
    // Bits 56, 55:47, 46:38 are all zero for BAR1.
    uint64_t pd1=root;
    for (unsigned i=0;i<3;++i) {
        uint64_t raw;
        if (!get(pd1,raw)) return false;
        save(raw);
        if (!directory(raw,4096,limit,pd1)) return false;
    }
    // Check 512 MiB boundaries first. Keep valid intermediate directories
    // for a bounded second pass over 2 MiB offsets within each slot.
    uint64_t directories[32]{};
    auto covers=[&](uint64_t pd0,unsigned first) {
        bool ok=true;
        for (uint64_t offset=0;offset<console && ok;offset+=1ULL<<21) {
            uint64_t big,small,table;
            const auto entry=pd0+(first+(offset>>21))*16;
            if (!get(entry,big) || !get(entry+8,small)) return false;
            const bool origin=pd0==directories[0] && !first && !offset;
            if (origin) { save(big); save(small); }
            if ((big&1) && !small) { ok=linear(big,offset); continue; }
            unsigned stride;
            if (!small && directory(big,256,limit,table)) stride=chunk;
            else if (!big && directory(small,4096,limit,table)) stride=4096;
            else return false;
            for (unsigned pos=0;pos<(1u<<21) && offset+pos<console;pos+=stride) {
                uint64_t leaf;
                if (!get(table+(pos/stride)*8,leaf)) return false;
                if (origin && !pos) save(leaf);
                if (!linear(leaf,offset+pos)) return false;
            }
        }
        return ok;
    };
    for (unsigned slot=0;slot<32;++slot) {
        uint64_t raw,pd0;
        if (!get(pd1+slot*8,raw)) return false;
        if (!slot) save(raw);
        if (raw&1) {
            if (!linear(raw,0)) continue;
        } else {
            if (!directory(raw,4096,limit,pd0)) continue;
            directories[slot]=pd0;
            if (!covers(pd0,0)) continue;
        }
        result.alias=uint64_t(slot)<<29;
        return true;
    }
    for (unsigned slot=0;slot<32;++slot) {
        if (!directories[slot]) continue;
        for (unsigned i=1;(uint64_t(i)<<21)+console<=(1ULL<<29);++i) {
            if (failed || result.reads>=18000) return false;
            if (!covers(directories[slot],i)) continue;
            result.alias=(uint64_t(slot)<<29)+(uint64_t(i)<<21);
            return true;
        }
    }
    return false;
}

// The measured 5080 layout has exactly four rows per 64 KiB block.
constexpr unsigned padded_pitch=16384, visible_width=2560, visible_height=1440;
static_assert(chunk==4*padded_pitch && console==padded_pitch*visible_height);
struct Baseline {
    uint32_t pixels[blocks][4];
    unsigned positions[4];
    bool padded;
    bool capture(const volatile uint8_t* base,bool padded_rows) {
        padded=padded_rows;
        constexpr unsigned tight[]={0,0x3ac4,0xa710,0xfffc};
        for (unsigned j=0;j<4;++j)
            positions[j]=padded ? j*padded_pitch+4*(j*(visible_width-1)/3) : tight[j];
        bool varied=false;
        for (unsigned i=0;i<blocks;++i) for (unsigned j=0;j<4;++j) {
            pixels[i][j]=*reinterpret_cast<const volatile uint32_t*>(base+i*chunk+positions[j]);
            if (pixels[i][j]!=pixels[0][0]) varied=true;
        }
        return varied;
    }
    template<class Read>
    unsigned count(Read& read) const {
        unsigned hits=0;
        for (unsigned i=0;i<blocks;++i) for (unsigned j=0;j<4;++j) {
            uint32_t pixel;
            if (!read(i*chunk+positions[j],pixel)) return hits;
            hits+=pixels[i][j]==pixel;
        }
        return hits;
    }
};
}
