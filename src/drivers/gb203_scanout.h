#pragma once
#include "gb203_desktop.h"

namespace nvidia::gr {
template<class Caps>
static bool display_classes(const Caps& caps) {
    if (caps.classes>100) return false;
    unsigned bits=0;
    for (unsigned i=0;i<caps.classes;++i) {
        switch (caps.oclass[i]) {
            case 0xca70: bits|=1; break; // display
            case 0xca7d: bits|=2; break; // core
            case 0xca7e: bits|=4; break; // window
        }
    }
    return bits==7;
}
template<class Bar,class IO>
static bool display_ready(Bar& bar,IO& io,const DisplayRoutes& routes) {
    if (!mode(bar)) return false;
    const auto a=bar(0x689000),b=bar(0x689080);
    io.progress("12A armed window 0 owner:",a&15);
    io.progress("12A armed window 1 owner:",b&15);
    io.progress("12A window 0 usage bounds:",bar(0x689010));
    io.progress("12A window 0 hidden or flips blocked:",(a>>8)&3);
    io.progress("12A head 0 active timing:",bar(0x68a070));
    const bool stable=a==0 && b==15 && a==bar(0x689000) && b==bar(0x689080);
    const bool known=routes.display.seen && routes.low.seen &&
        routes.display.stall==154 && routes.low.stall==178 &&
        routes.display.nonstall==UINT32_MAX && routes.low.nonstall==UINT32_MAX;
    io.progress("12A matched R570 DISP and DISP_LOW:",known);
    return stable && known;
}

// Dry-run template. The live channel preserves the firmware format
// and pitch and only changes the address after checking the layout.
// R570 clca7e.h and nvkms-evo{3,4}.c use pitch/64 and physical NVM.
// The bank must already have passed the physical range and readback checks.
struct FlipDraft {
    struct Pair { unsigned method,value; };
    Pair words[7]{};
    static FlipDraft build(uint64_t base) {
        return {{{0x224,frame_width|(frame_height<<16)}, {0x22c,0xe6},
                 {0x230,vram::display_pitch/64}, {0x658,unsigned(base>>32)},
                 {0x670,unsigned(base)|5u}, {0x308,1}, {0x200,1}}};
    }
    bool valid(uint64_t root,unsigned slot) const {
        if (slot>=2 || root!=0x3e4600000ULL) return false;
        constexpr unsigned methods[]={0x224,0x22c,0x230,0x658,0x670,0x308,0x200};
        for (unsigned i=0;i<7;++i) if (words[i].method!=methods[i]) return false;
        const auto addr=(uint64_t(words[3].value)<<32)|(words[4].value&~15u);
        return addr==vram::candidate(root,slot) && !(addr&(span-1)) &&
            (words[4].value&15)==5 && words[0].value==0x05a00a00 &&
            words[1].value==0xe6 && words[2].value==256 &&
            words[5].value==1 && words[6].value==1;
    }
};

// The native entry seeds both banks from the same frozen, padded boot
// desktop in the already mapped host snapshot. The diagnostic path uses
// the verified packed preview. No visible bank is written here.
// An uncertain submission must stop the session. A preflight refusal is
// harmless and leaves the existing two-band path usable.
template<class Window,class IO,class Head,class Safe>
static bool stage_pair(Desktop& live,Window& w,IO& io,Head& head,Safe safe,const rm::Trace& t,
                       const uint32_t* desktop=nullptr) {
    const auto root=t.vram.root;
    if (!t.vram.scan_pair || !t.vram.verified || !t.graphics.isolated || !vram::eligible(t) ||
        root!=t.info.region[1].limit+1-3*span || !display_classes(t.caps) ||
        vram::candidate(root,0)<scratch+(1u<<28)+span ||
        live.next_ce!=vram::frames+3 || !safe()) return false;
    for (unsigned i=0;i<2;++i) {
        const auto base=vram::candidate(root,i);
        // Mark padding with bank-specific sentinels before DMA.
        for (unsigned page=0;page<vram::console_end/span;++page) {
            auto* p=w.page(base+page*span);
            if (!p || io.expired()) return false;
            for (unsigned k=0;k<4;++k)
                p[k*frame_stride+frame_width]=guard^(i<<16)^(4*page+k);
        }
        __asm__ volatile("mfence" ::: "memory");
        const unsigned j=live.next_ce++;
        auto cmd=Desktop::packet(j,{0,0,frame_width,frame_height},false,false,true);
        if (cmd.count!=16 || cmd.data[8]!=vram::back || cmd.data[11]!=vram::display_pitch) return false;
        cmd.data[8]=vram::candidate_va(i);
        if (desktop) {
            cmd.data[6]=vram::host_snapshot;
            cmd.data[10]=vram::display_pitch;
            __asm__ volatile("mfence" ::: "memory");
        }
        if (!live.copies.submit(w,io,head,safe,root,0x400d0003,true,j,cmd,true)) return false;
    }
    // Check both AFTER writing the second, so an alias cannot pass.
    for (unsigned i=0;i<2;++i) {
        const auto base=vram::candidate(root,i);
        for (unsigned y=0;y<frame_height;y+=4) {
            auto* p=w.page(base+y/4*span);
            if (!p || io.expired()) return false;
            for (unsigned k=0;k<4;++k,p+=frame_stride) {
                const unsigned pos=(y+k)*frame_width,probe=(197*(y+k))%frame_width;
                auto expected=[&](unsigned x) {
                    return desktop ? desktop[(y+k)*frame_stride+x] : pixel(pos+x);
                };
                if (p[0]!=expected(0) || p[probe]!=expected(probe) ||
                    p[frame_width-1]!=expected(frame_width-1) ||
                    p[frame_width]!=(guard^(i<<16)^(y+k))) return false;
            }
        }
        io.progress("12C verified ISO candidate base in 64K pages:",unsigned(base/span));
        if (!FlipDraft::build(base).valid(root,i)) return false;
    }
    io.checkpoint("12C both candidate surfaces passed all-row and padding samples");
    if (desktop) io.checkpoint("15A both banks match captured desktop");
    io.checkpoint("12D two CA7E flip drafts verified before channel setup");
    return safe();
}
}
