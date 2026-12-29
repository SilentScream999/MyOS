#pragma once
#include <stdint.h>
#include <stddef.h>

// AMD 48882, IVRS / IVHD and host translation. Pure parsing and read-only
// inspection shared by the kernel and the synthetic firmware tests.
namespace amd_ivrs {
inline uint64_t le(const uint8_t* p,unsigned n) {
    uint64_t v=0;
    for (unsigned i=0;i<n;++i) v|=uint64_t(p[i])<<(8*i);
    return v;
}
struct Route {
    uint64_t mmio;
    uint16_t unit,cap,requester;
    uint8_t format,match;
    bool memory_rule;
};
enum class Result { found, malformed, unsupported, missing, ambiguous };

// Match the GPU requester ID, including source-ID alias ranges. An explicit
// entry is more specific than ALL. Multiple scopes must agree on the unit.
static Result resolve(const uint8_t* t,size_t available,uint16_t segment,uint16_t rid,Route& out) {
    out={};
    if (!t || available<48 || le(t,4)!=0x53525649) return Result::malformed;
    const size_t bytes=le(t+4,4);
    if (bytes<48 || bytes>available || bytes>1048576) return Result::malformed;
    uint8_t sum=0;
    for (size_t i=0;i<bytes;++i) sum+=t[i];
    if (sum) return Result::malformed;
    bool memory=false;
    for (size_t pos=48;pos<bytes;) {
        const auto* h=t+pos;
        if (bytes-pos<4) return Result::malformed;
        const unsigned len=le(h+2,2);
        if (len<4 || len>bytes-pos) return Result::malformed;
        pos+=len;
        const uint8_t type=h[0];
        if (type>=0x20 && type<=0x22) {
            if (len<32) return Result::malformed;
            const unsigned first=le(h+4,2),last=le(h+6,2);
            if (type==0x22 && last<first) return Result::malformed;
            if (le(h+8,2)==segment && (type==0x20 || (type==0x21 && rid==first) ||
                (type==0x22 && first<=rid && rid<=last))) memory=true;
            continue;
        }
        if (type!=0x10 && type!=0x11 && type!=0x40) return Result::unsupported;
        unsigned off=type==0x10 ? 24 : 40;
        if (len<off) return Result::malformed;
        if (le(h+16,2)!=segment) continue;
        Route unit{le(h+8,8),uint16_t(le(h+4,2)),uint16_t(le(h+6,2)),rid,type,0,false};
        bool range=false,alias=false;
        unsigned start=0,source=0;
        while (off<len) {
            const auto* e=h+off;
            const uint8_t kind=e[0];
            unsigned size=kind<64 ? 4 : 8;
            if (kind==0xf0) {
                if (len-off<22) return Result::malformed;
                size=22+e[21];
            }
            if (size>len-off) return Result::malformed;
            off+=size;
            const unsigned id=le(e+1,2);
            if (kind==0 || kind==0x40) continue;
            if (range && kind!=4) return Result::malformed;
            uint8_t rank=0;
            uint16_t effective=rid;
            switch (kind) {
            case 1: rank=1; break;
            case 2: case 0x42: case 0x46:
                if (id==rid) {
                    rank=3;
                    if (kind==0x42) effective=le(e+5,2);
                }
                break;
            case 3: case 0x43: case 0x47:
                start=id; range=true; alias=kind==0x43;
                if (alias) source=le(e+5,2);
                break;
            case 4:
                if (!range || id<start) return Result::malformed;
                range=false;
                if (start<=rid && rid<=id) {
                    rank=2;
                    if (alias) effective=source;
                }
                break;
            case 0x48: case 0xf0: break; // IOAPIC, HPET and ACPI-only devices
            default: return Result::unsupported;
            }
            if (!rank || rank<unit.match) continue;
            if (rank==unit.match && unit.requester!=effective) return Result::ambiguous;
            unit.match=rank;
            unit.requester=effective;
        }
        if (range) return Result::malformed;
        if (!unit.match) continue;
        if (out.match && (out.unit!=unit.unit || out.cap!=unit.cap || out.mmio!=unit.mmio ||
                          out.requester!=unit.requester)) return Result::ambiguous;
        if (unit.format>=out.format) out=unit;
    }
    out.memory_rule=memory;
    return out.match ? Result::found : Result::missing;
}

// Called only after resolve() has validated the whole IVRS. Include every
// applicable IVMD, regardless of whether it precedes the IVHD in the table.
template<class Visit>
static bool memory_ranges(const uint8_t* t,size_t bytes,uint16_t seg,uint16_t id,Visit visit) {
    if (!t || bytes<48 || bytes>1048576 || le(t+4,4)!=bytes) return false;
    for (size_t off=48;off<bytes;) {
        if (bytes-off<4) return false;
        const auto* h=t+off;
        const size_t len=le(h+2,2);
        if (len<4 || len>bytes-off) return false;
        off+=len;
        if (h[0]<0x20 || h[0]>0x22) continue;
        if (len<32) return false;
        if (le(h+8,2)!=seg) continue;
        const auto first=le(h+4,2),last=le(h+6,2);
        if (h[0]==0x21 && id!=first) continue;
        if (h[0]==0x22 && (last<first || id<first || id>last)) continue;
        const uint64_t base=le(h+16,8),size=le(h+24,8);
        if (!size || size>UINT64_MAX-base || !visit(h[1],base,size)) return false;
    }
    return true;
}

// AMD secure device capability, type 3. Never open a disabled MMIO window.
template<class Read>
static bool pci_matches(const Route& r, Read read) {
    if (r.cap<0x40 || r.cap>0xf4 || (r.cap&3) || r.mmio<0x100000 ||
        (r.mmio&0x3fff) || r.mmio>=(1ULL<<52)) return false;
    const unsigned vendor=read(0)&0xffff;
    if (vendor!=0x1022 && vendor!=0x1002) return false;
    if ((read(r.cap)&0x700ff)!=0x3000f) return false;
    const uint32_t low=read(r.cap+4),high=read(r.cap+8);
    return (low&1) && ((uint64_t(high)<<32)|(low&0xffffc000u))==r.mmio;
}

constexpr uint64_t address_mask=0x000ffffffffff000ULL;
constexpr uint64_t rw=3ULL<<61;
enum class Access { identity, denied, remapped, unknown };

// Only the conventional, unsegmented DTE and consecutive host levels are
// supported. Refuse nested/guest roots and nonstandard page sizes.
static bool dte_address(uint64_t control,uint64_t table,uint16_t rid,uint64_t& addr) {
    if (!(control&1) || ((control>>34)&7) || (table&~(address_mask|511ULL))) return false;
    uint64_t base=table&address_mask,offset=uint64_t(rid)*32;
    if (!base || offset>=((table&511)+1)*4096) return false;
    addr=base+offset;
    return true;
}
template<class Read>
static Access walk(uint64_t root,uint64_t page,Read& read) {
    if (!(root&1) || (root&(3ULL<<54)) || (page&4095) || page>=(1ULL<<52))
        return Access::unknown;
    if (!(root&2) || (root&rw)!=rw) return Access::denied;
    unsigned level=(root>>9)&7;
    if (!level) return Access::identity;
    if (level>6 || (level<6 && (page>>(12+9*level)))) return Access::unknown;
    while (level) {
        const unsigned shift=12+9*(level-1);
        const uint64_t base=root&address_mask;
        uint64_t pte;
        if (!base || !read(level,base+8*((page>>shift)&511),pte) || pte==UINT64_MAX)
            return Access::unknown;
        if (!(pte&1) || (pte&rw)!=rw) return Access::denied;
        const unsigned next=(pte>>9)&7;
        if (!next) {
            if (level>3) return Access::unknown;
            const uint64_t mask=(1ULL<<shift)-1;
            if (pte&address_mask&mask) return Access::unknown;
            return (pte&address_mask)==(page&~mask) ? Access::identity : Access::remapped;
        }
        if (next!=level-1) return Access::unknown;
        root=pte;
        level=next;
    }
    return Access::unknown;
}
} // namespace amd_ivrs
