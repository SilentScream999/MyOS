#pragma once
#include "gb203_rm.h"

namespace nvidia::vram {
// Thirty-eight boot-lifetime 64 KiB blocks in the RM-reported VRAM pool.
// Physical order: upload, backup, strip, channel state, FIFO and pushbuffer, tables, test page.
constexpr uint64_t span=65536,console_end=0x1680000,va=0x200000000ULL;
constexpr uint64_t server=0x100000000ULL,server_bytes=1ULL<<29;
constexpr uint64_t fifo_va=va+span,push_va=fifo_va+4096;
// PTEs 2 and 3 hold private sources. PTEs 4..19 hold the packed desktop upload.
constexpr unsigned display_pitch=16384,display_y=704,display_rows=32;
constexpr unsigned display_base=display_y*display_pitch,display_bytes=display_rows*display_pitch;
static_assert(display_base%span==0 && display_bytes==8*span && display_base+display_bytes<=console_end);
constexpr unsigned shifts[]={56,47,38,29};
static bool eligible(const rm::Trace& t) {
    const auto& s=t.info;
    if (t.caps.valid!=15 || t.caps.arch!=0x1b0 || t.caps.impl!=3 ||
        t.caps.revision!=0xa1 || t.caps.classes>100 || !s.uefi ||
        s.bytes!=0x3faf00000ULL || s.regions!=5) return false;
    bool advertised=false;
    for (unsigned i=0;i<t.caps.classes;++i) advertised|=t.caps.oclass[i]==rm::va_class;
    if (!advertised) return false;
    // Match the 6C desktop layout. Reject gaps, overlaps and ambiguous
    // reservations rather than inferring ownership from a physical address.
    uint64_t next=0;
    for (unsigned i=0;i<s.regions;++i) {
        const auto& r=s.region[i];
        if (r.base!=next || r.limit<r.base || r.limit>=s.bytes || r.protected_memory)
            return false;
        next=r.limit+1;
        if (i==1) {
            if (r.base!=console_end || next!=0x3e4630000ULL || r.reserved ||
                r.compressed!=1 || r.iso!=1) return false;
        } else if (r.reserved!=next-r.base) return false;
    }
    const auto end=s.region[1].limit+1;
    return next==s.bytes && s.bar1>=end && s.bar1<s.bytes && !(s.bar1&4095) &&
        s.bar2>=end && s.bar2<s.bytes && !(s.bar2&4095) &&
        s.non_wpr>=end && s.non_wpr<s.bytes && s.frts>=end && s.frts<s.bytes;
}
static bool reserve(rm::Trace& t) {
    if (t.vram.root || !eligible(t)) return false;
    // Leave a 64 KiB guard at the high edge of the free region.
    t.vram.root=t.info.region[1].limit+1-3*span;
    return true;
}
// GH100 VER3 directories, dual PD0 (large half), 64 KiB pitched pages.
// The firmware owns the separate 512 MiB slot starting at 4 GiB.
constexpr unsigned screen=1u<<21, upload=4*span, upload_b=13u<<21, stage_pages=16;
static uint64_t descriptor(uint64_t root,unsigned offset) {
    switch (offset) {
    case 0: return (root+4096)|0x12;
    case 4096: return (root+8192)|0x12;
    case 8192: return (root+12288)|0x12;
    case 12288+8*(va>>29): return (root+16384)|0x12;
    case 16384: return (root+20480)|0x12;
    case 20480: return (root+span)|0x81;
    case 20488: return (root-span)|0x81;
    case 20496: return (root-3*span)|0x81;
    case 20504: return (root-4*span)|0x81;
    default:
        // Packed upload buffer below the strip pages. PD0 slots 1..12
        // map only the verified console, with 32 large PTEs per slot.
        if (offset>=20512 && offset<20512+stage_pages*8 && !(offset&7))
            return (root-(4+stage_pages)*span+(offset-20512)/8*span)|0x81;
        if (offset>=16400 && offset<16400+13*16 && !(offset&15))
            return (root+24576+(offset-16400)/16*256)|0x12;
        constexpr unsigned second=24576+12*256;
        if (offset>=second && offset<second+stage_pages*8 && !(offset&7))
            return (root-(4+2*stage_pages)*span+(offset-second)/8*span)|0x81;
        if (offset>=24576 && offset<24576+console_end/span*8 && !(offset&7))
            return ((offset-24576)/8*span)|0x81;
        return 0;
    }
}
// Private 14.0625 MiB image with 32 KiB of guards on each side.
constexpr unsigned pixels=2560*1440, frame_pages=226, margin=span/8;
static_assert((pixels+2*margin)*4==frame_pages*span);
constexpr uint64_t frame_base(uint64_t root) { return root-(7+frame_pages)*span; }
constexpr unsigned scanout=32u<<20, frames=256, param_pages=8;
constexpr uint64_t ce_inst(uint64_t root) { return frame_base(root)-span; }
constexpr uint64_t params(uint64_t root) { return ce_inst(root)-param_pages*span; }
static_assert(frames*2048==param_pages*span && frames+3<480);
constexpr unsigned host_snapshot=64u<<20;
constexpr unsigned composed=96u<<20;
constexpr uint64_t composed_base(uint64_t root) { return params(root)-frame_pages*span; }
// A private pitch-linear target with an unmapped VA tail and physical
// separation from the two packed shader surfaces.
constexpr unsigned back=128u<<20;
constexpr uint64_t back_base(uint64_t root) { return composed_base(root)-span-console_end; }
static_assert(composed+frame_pages*span<back && back+console_end<512u<<20);
constexpr unsigned host_back=160u<<20;
constexpr uint64_t program_base(uint64_t root) { return back_base(root)-span; }
static_assert(back+console_end<host_back && host_back+console_end<(1u<<29));
constexpr bool valid_snapshot(uint64_t base) {
    return base && !(base&(span-1)) && base<=(1ULL<<47)-2*console_end;
}
// Only the shader path uses this layout. Two extra PD0s address
// privileged context pages and local-memory backing respectively.
// Two linear ISO candidates below program storage, separated from
// each other and adjacent allocations by unmapped 64 KiB pages.
constexpr uint64_t candidate(uint64_t root,unsigned slot) {
    return program_base(root)-(2-slot)*(console_end+span);
}
constexpr unsigned candidate_va(unsigned slot) { return (192+slot*32)<<20; }
// Eight private packed captures. Only the 200 Hz scan-pair layout
// installs this table. Each 16 MiB slot ends in an unmapped tail.
constexpr unsigned layers=8,layer_pages=pixels*4/span;
static_assert(layer_pages==225 && layer_pages*span==pixels*4);
constexpr unsigned layer_va(unsigned i) { return (256+16*i)<<20; }
constexpr uint64_t layer_table(uint64_t root) { return candidate(root,0)-6*span; }
constexpr uint64_t layer_base(uint64_t root,unsigned i) {
    return layer_table(root)-uint64_t(layers-i)*(16u<<20);
}
constexpr uint64_t layer_leaf(uint64_t root,unsigned k) {
    return k<layers*256 && k%256<layer_pages ? (layer_base(root,k/256)+(k%256)*span)|0x81 : 0;
}
static uint64_t isolated(uint64_t root,unsigned off,uint64_t host=0,bool pair=false) {
    constexpr unsigned pd_layers=16384+(layer_va(0)>>21)*16;
    if (pair && off>=pd_layers && off<pd_layers+layers*8*16 && !(off&15))
        return (layer_table(root)+(off-pd_layers)/16*256)|0x12;
    if (pair) for (unsigned i=0;i<2;++i) {
        const unsigned pd=16384+(candidate_va(i)>>21)*16,pt=57344+i*4096;
        if (off>=pd && off<pd+12*16 && !(off&15))
            return (root+pt+(off-pd)/16*256)|0x12;
        if (off>=pt && off<pt+console_end/span*8 && !(off&7))
            return (candidate(root,i)+(off-pt)/8*span)|0x81;
    }
    if (off==20480+20*8) return program_base(root)|0x81;
    constexpr unsigned back_pd=16384+64*16;
    if (off>=back_pd && off<back_pd+12*16 && !(off&15))
        return (root+49152+(off-back_pd)/16*256)|0x12;
    if (off>=49152 && off<49152+console_end/span*8 && !(off&7))
        return (back_base(root)+(off-49152)/8*span)|0x81;
    constexpr unsigned output_pd=16384+48*16;
    if (off>=output_pd && off<output_pd+8*16 && !(off&15))
        return (root+45056+(off-output_pd)/16*256)|0x12;
    if (off>=45056 && off<45056+frame_pages*8 && !(off&7))
        return (composed_base(root)+(off-45056)/8*span)|0x81;
    if (valid_snapshot(host)) {
        // Second coherent read-only aperture, same pinned allocation.
        constexpr unsigned backdrop_pd=16384+80*16;
        if (off>=backdrop_pd && off<backdrop_pd+12*16 && !(off&15))
            return (root+53248+(off-backdrop_pd)/16*256)|0x12;
        if (off>=53248 && off<53248+console_end/span*8 && !(off&7))
            return (host+console_end+(off-53248)/8*span)|(0x1d<<3)|(2<<1)|1;
        constexpr unsigned host_pd=16384+32*16;
        if (off>=host_pd && off<host_pd+12*16 && !(off&15))
            return (root+40960+(off-host_pd)/16*256)|0x12;
        // VER3 valid, system coherent, regular RO/no atomic/uncached ACD.
        if (off>=40960 && off<40960+console_end/span*8 && !(off&7))
            return (host+(off-40960)/8*span)|(0x1d<<3)|(2<<1)|1;
    }
    if (off==20504) return (root-5*span)|0x81;
    if (off>=20512 && off<20512+param_pages*8 && !(off&7))
        return (params(root)+(off-20512)/8*span)|0x81;
    // Separate 32 MiB VA offset for the validated padded firmware surface.
    constexpr unsigned pd=16384+16*16;
    if (off>=pd && off<pd+12*16 && !(off&15))
        return (root+36864+(off-pd)/16*256)|0x12;
    if (off>=36864 && off<36864+console_end/span*8 && !(off&7))
        return ((off-36864)/8*span)|0x81;
    // VA + 2 MiB maps the private frame instead of the physical console.
    if (off>=16400 && off<16400+8*16 && !(off&15))
        return (root+32768+(off-16400)/16*256)|0x12;
    if (off>=32768 && off<32768+frame_pages*8 && !(off&7))
        return (frame_base(root)+(off-32768)/8*span)|0x81;
    if (off==12288+8*17) return (root+24576)|0x12;
    if (off==12288+8*18) return (root+28672)|0x12;
    if (off>=24576 && off<32768 && !(off&15)) {
        const unsigned table=(off-24576)/4096,slot=(off%4096)/16;
        if (table && slot>=128) return 0;
        return (root-(6+table)*span+slot*256)|0x12;
    }
    if (off<16400 || off==20480 || off==20488 || off==20496) return descriptor(root,off);
    return 0;
}
static uint32_t word(uint64_t root,unsigned off,bool shader=false,uint64_t host=0,bool pair=false) {
    if (off>=span) return 0x6d203000u ^ ((off/4)*0x9e3779b9u);
    return uint32_t((shader ? isolated(root,off&~7u,host,pair) : descriptor(root,off&~7u)) >> ((off&4)*8));
}
template<class Window>
static bool check(const rm::Trace& t,Window& w,bool initialize) {
    const auto& m=t.vram;
    if (m.scan_pair && (!m.snapshot_pa || !t.graphics.isolated)) return false;
    if (m.snapshot_pa && (!t.graphics.isolated || !valid_snapshot(m.snapshot_pa))) return false;
    if (!eligible(t) || m.root!=t.info.region[1].limit+1-3*span ||
        m.pending || (initialize && (m.prepared || m.completed))) return false;
    // Instance, RAMFC and USERD become firmware-owned during CA6F allocation.
    // The second mapped page must remain empty until the one-shot copy.
    for (unsigned i=1;i<=2;++i) {
        if (i==2 && (t.channel.pending || t.channel.completed>=3)) continue;
        auto* p=w.page(m.root-i*span);
        if (!p) return false;
        if (initialize) {
            for (unsigned j=0;j<span/4;++j) p[j]=0;
            __asm__ volatile("mfence" ::: "memory");
        }
        for (unsigned j=0;j<span/4;++j) if (p[j]) return false;
    }
    for (unsigned i=0;i<2;++i) {
        auto* p=w.page(m.root+i*span);
        if (!p) return false;
        if (initialize) {
            for (unsigned j=0;j<span/4;++j) p[j]=word(m.root,i*span+4*j,t.graphics.isolated,m.snapshot_pa,m.scan_pair);
            __asm__ volatile("mfence" ::: "memory");
        }
        for (unsigned j=0;j<span/4;++j) {
            const unsigned off=i*span+4*j;
            if (m.completed>=2 && (off&~7u)==12288+8*(server>>29)) continue;
            if (p[j]!=word(m.root,off,t.graphics.isolated,m.snapshot_pa,m.scan_pair)) return false;
        }
    }
    return true;
}

// Nouveau rm/r535/vmm.c, R570.144 NV_VASPACE_ALLOCATION_PARAMETERS,
// NV90F1_CTRL_VASPACE_COPY_SERVER_RESERVED_PDES and NV0080 DMA SET_PAGE_DIRECTORY.
template<class IO>
static rm::State submit(fw::BootBlock& b,IO& io,rm::Trace& t) {
    using namespace rm;
    auto& m=t.vram;
    const unsigned index=2+t.requests;
    if (!m.prepared || !m.verified || m.pending || m.completed>=3 || !eligible(t) ||
        m.root!=t.info.region[1].limit+1-3*span ||
        t.client!=Client::allocated || t.depth!=levels || t.state!=State::ready ||
        t.caps.done!=control_count || t.requests!=discovery_replies+t.graphics.replies+m.completed ||
        t.requests!=t.replies || t.consumed!=index || b.command.header.write!=index ||
        __atomic_load_n(&b.status.header.read,__ATOMIC_ACQUIRE)!=index) return State::invalid_queue;
    for (unsigned i=0;i<levels;++i)
        if (t.handles[i]!=hierarchy[i].handle) return State::invalid_queue;
    auto result=poll(b,io,t,true);
    if (result!=State::drained) return result;
    auto* p=entry(b.command,index);
    for (unsigned i=0;i<page;++i) p[i]=0;
    auto* a=p+envelope+header;
    put(a,client_id);
    if (!m.completed) {
        put(a+4,device_id); put(a+8,va_handle); put(a+12,va_class); put(a+20,48);
        put(a+alloc_header+4,8); // new, externally owned address space
        seal(p,index,rm_alloc,alloc_header+48,t.requests);
    } else {
        const bool copy=m.completed==1;
        const unsigned size=copy ? 184 : 32;
        put(a+4,copy ? va_handle : device_id);
        put(a+8,copy ? copy_reserved : set_directory); put(a+16,size);
        auto* v=a+control_header;
        if (copy) {
            put(v+8,server_bytes,8); put(v+16,server,8); put(v+24,server+server_bytes-1,8);
            put(v+32,4);
            for (unsigned i=0;i<4;++i) {
                auto* l=v+40+24*i;
                put(l,m.root+i*4096,8); put(l+8,i ? 4096 : 16,8);
                put(l+16,1); l[20]=shifts[i];
            }
        } else {
            put(v,m.root,8); put(v+8,2); put(v+16,va_handle);
        }
        seal(p,index,control_rpc,control_header+size,t.requests);
    }
    if (io.expired()) return State::timeout;
    m.pending=true; m.status=UINT32_MAX; m.verified=false;
    ++t.requests;
    __atomic_store_n(&b.command.header.write,index+1,__ATOMIC_RELEASE);
    io.notify();
    return poll(b,io,t);
}
}
