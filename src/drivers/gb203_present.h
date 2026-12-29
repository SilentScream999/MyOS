#pragma once
#include "gb203_channel.h"

namespace nvidia::present {
constexpr unsigned width=384,rows=vram::display_rows,x=(2560-width)/2;
constexpr unsigned stride=vram::display_pitch/4,words=rows*stride,packed=width*rows;
constexpr unsigned target=vram::screen+vram::display_base+4*x;
static_assert(x+width<=2560 && packed*4<=vram::span && words*4==vram::display_bytes);
static_assert(channel::total+2<channel::entries && 4096+(channel::total+2)*128<=vram::span);

// Exact scanout layout observed on the 5080. Capture while BAR1 still
// addresses the firmware console. Include row padding for guard checks.
struct Strip {
    uint32_t saved[words];
    bool captured=false,dirty=false,drawn=false,restored=false;
    bool capture(const volatile uint32_t* base,unsigned w,unsigned h,unsigned pitch,unsigned bpp) {
        if (captured || !base || w!=2560 || h!=1440 || pitch!=vram::display_pitch || bpp!=32)
            return false;
        for (unsigned i=0;i<words;++i) saved[i]=base[vram::display_base/4+i];
        captured=true;
        return true;
    }
    static uint32_t color(unsigned col,unsigned row) {
        constexpr uint32_t bars[]={0xff3344,0xff9420,0xffe434,0x38db63,
                                   0x00dfff,0x3270ff,0x963aff,0xff42d5};
        if (row<2 || col<2 || row>=rows-2 || col>=width-2) return 0xffffffff;
        if (row==2 || col==2 || row==rows-3 || col==width-3) return 0xff000000;
        return 0xff000000|bars[col/(width/8)];
    }
    template<class Window>
    bool compare(Window& window,bool painted,bool repair=false) const {
        if (!captured || (repair && painted)) return false;
        constexpr unsigned block=vram::span/4;
        for (unsigned b=0;b<words;b+=block) {
            auto* page=window.page(vram::display_base+4*b);
            if (!page) return false;
            for (unsigned j=0;j<block;++j) {
                const unsigned i=b+j,col=i%stride;
                const auto expected=painted && col>=x && col<x+width ?
                    color(col-x,i/stride) : saved[i];
                if (page[j]==expected) continue;
                if (!repair) return false;
                page[j]=expected;
                __asm__ volatile("mfence" ::: "memory");
                if (page[j]!=expected) return false;
            }
        }
        return true;
    }
    template<class Window>
    bool stage(Window& window,uint64_t root,bool original,bool write) const {
        auto* p=window.page(root-(original ? 4 : 3)*vram::span);
        if (!p) return false;
        for (unsigned pass=write ? 0 : 1;pass<2;++pass) {
            for (unsigned i=0;i<packed;++i) {
                const unsigned row=i/width,col=i%width;
                const auto pixel=original ? saved[row*stride+x+col] : color(col,row);
                if (!pass) p[i]=pixel;
                else if (p[i]!=pixel) return false;
            }
            __asm__ volatile("mfence" ::: "memory");
        }
        return true;
    }
    static channel::Packet packet(bool original,unsigned signal) {
        channel::Packet p{};
        p.emit(channel::method(0x240,3)); p.address(channel::fence); p.emit(signal);
        p.emit(channel::method(0x400,4)); p.address((original ? 3 : 2)*vram::span); p.address(target);
        p.emit(channel::method(0x410,4)); p.emit(4*width); p.emit(vram::display_pitch);
        p.emit(4*width); p.emit(rows);
        p.emit(channel::method(0x300,1)); p.emit(0x38e);
        return p;
    }
    template<class IO,class Window,class Sample,class Ready>
    bool run(rm::Trace& t,IO& io,Window& w,Sample sample,Ready ready) {
        auto& c=t.channel;
        const auto root=t.vram.root;
        if (!captured || dirty || drawn || !c.marker_seen || !c.copy_sent ||
            c.verified_entries!=channel::total || !vram::eligible(t) ||
            root!=t.info.region[1].limit+1-3*vram::span || !ready()) return false;
        io.checkpoint("8D [28d] checking held scanout and private sources");
        auto* table=w.page(root);
        if (!table) return false;
        for (unsigned pos=16384;pos<24576+13*256;pos+=4)
            if (table[pos/4]!=vram::word(root,pos)) return false;
        if (!compare(w,false) || !stage(w,root,true,true) || !stage(w,root,false,true)) return false;
        for (unsigned pass=0;pass<2;++pass) {
            const unsigned index=channel::total+pass,signal=0x8a000001+pass;
            if (!ready() || !stage(w,root,true,false)) return false;
            io.checkpoint(pass ? "8D [28f] GPU restoring original pixels" :
                                 "8D [28e] GPU presenting centered color strip");
            dirty=true; // even an unacknowledged command might have reached scanout
            if (!channel::execute(t,io,w,sample,index,packet(pass,signal),signal)) return false;
            if (!compare(w,!pass)) {
                io.checkpoint("8D scanout or row guard mismatch");
                return false;
            }
            ++c.verified_entries;
            if (!pass) {
                drawn=true;
                io.checkpoint("8D strip and row guards verified");
                io.hold_strip();
            } else {
                dirty=false;
                restored=true;
                io.checkpoint("8D original 32 scanlines verified");
            }
        }
        return true;
    }
};
}
