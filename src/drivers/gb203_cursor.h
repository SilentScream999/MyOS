#pragma once
#include "gb203_flip.h"

namespace nvidia::gr {
// Head zero only. Nouveau r535_curs_init, headca7d_curs_set and
// NVIDIA MoveCursorC3. The presenter alone owns PRAMIN and both queues.
struct CursorPlane {
    using F=FlipChannel;
    static constexpr unsigned pio=0x6d8000,head=0x68a000;
    // Two 32x32 ARGB images in the private gap following the notifier page.
    static constexpr uint64_t image=F::notes+span;
    static_assert(image+8192<=F::address(0) && image>=F::notes+span);
    struct State {
        unsigned bounds,control,blend,hi,lo;
        bool operator==(const State&) const = default;
        template<class IO> static State read(IO& io) {
            return {io.read(head+0x30),io.read(head+0x9c),io.read(head+0xa0),
                    io.read(head+0x170),io.read(head+0x178)};
        }
        bool available() const {
            return (bounds&7)<=4 && !(control&0x80000000) && !(lo&1) &&
                !(control&0x70000c00) && ((control&255)==0xcf || (control&255)==0xe9) &&
                !(blend&~0x11ffffu) && !hi && (lo==0 || lo==4);
        }
        State enabled(unsigned bank) const {
            const auto pa=image+4096*bank;
            return {bounds|unsigned(!(bounds&7)),0x80c0c0cf,0x72ff,
                    unsigned(pa>>32),unsigned(pa)|5};
        }
    } saved{},current{};
    bool owned=false,dirty=false,active=false;
    unsigned position=~0u,bank=0,moves=0,shapes=0,retries=0;
    unsigned locks=0,windows=0;
    template<class IO> bool space(IO& io) {
        for(unsigned i=0;i<128;++i) {
            const unsigned free=io.read(pio+8);
            if (free>63) return false;
            if (free) return true;
            ++retries;
            __asm__ volatile("pause");
        }
        return false;
    }
    template<class IO> bool move(IO& io,int x,int y) {
        if (!owned) return false;
        if (x<0 || y<0 || x>=int(frame_width) || y>=int(frame_height)) x=y=-64;
        const unsigned next=(unsigned(x)&65535)|(unsigned(y)<<16);
        if (position==next) return true;
        if (!space(io)) return false;
        io.cursor_method(0x208,next);
        if (!space(io)) return false;
        io.cursor_method(0x200,0);
        position=next;
        ++moves;
        return true;
    }
    // A core UPDATE must never latch stale assembly timing after allocation.
    // Compare the firmware head, routing and disabled cursor to armed state.
    template<class Bar,class IO> bool compatible(Bar& bar,IO& io) const {
        constexpr unsigned offsets[]={0x30,0x64,0x68,0x6c,0x70,0x98,0x9c,0xa0,0x170,0x178};
        for(unsigned off:offsets) {
            const auto assembled=bar(0x682000+off),armed_value=io.read(head+off);
            if (assembled==armed_value && assembled!=~0u) continue;
            io.progress("15B.1 mismatch offset:",off);
            io.progress("15B.1 assembly value:",assembled);
            io.progress("15B.1 armed value:",armed_value);
            return false;
        }
        if (!saved.available() || !(State::read(io)==saved)) {
            io.progress("15B.1 rejected inherited blend:",saved.blend);
            io.progress("15B.1 rejected inherited address high:",saved.hi);
            return false;
        }
        const unsigned regs[]={head+0x98,head+0x17c,F::core_user+0x20c,F::core_user+0x264};
        const unsigned masks[]={~0u,1u,0x1000u,1u};
        for(unsigned i=0;i<4;++i) {
            const unsigned value=io.read(regs[i]);
            if (!(value&masks[i])) continue;
            io.progress("15B.1 conflicting register:",regs[i]);
            io.progress("15B.1 conflicting value:",value);
            return false;
        }
        if (!F::head_ok(io) || io.read(F::core_user+0x218)!=locks ||
            io.read(F::core_user+0x21c)!=windows) {
            io.checkpoint("15B.1 head or interlocks changed");
            return false;
        }
        return true;
    }
    template<class IO,class Bar,class Call>
    bool acquire(F& f,IO& io,Bar& bar,rm::Trace& t,Call call) {
        bool found=false;
        if (t.caps.classes>100 || !f.active || !f.idle(io) || f.pending!=F::none ||
            f.front!=F::original || f.core_put || t.requests+5>=rm::slots-1) return false;
        for(unsigned i=0;i<t.caps.classes;++i) found|=t.caps.oclass[i]==0xca7a;
        saved=current=State::read(io);
        locks=io.read(F::core_user+0x218);
        windows=io.read(F::core_user+0x21c);
        io.progress("15B CA7A advertised:",found);
        io.progress("15B head usage bounds:",saved.bounds);
        io.progress("15B inherited cursor control:",saved.control);
        io.progress("15B inherited cursor address:",saved.lo);
        io.progress("15B assembled raster:",bar(0x682064));
        io.progress("15B.1 core flags:",locks);
        io.progress("15B.1 window flags:",windows);
        // NVCA7D_SET_INTERLOCK_FLAGS also defines bit 16 (WITH_CORE).
        // Preserve it in assembly only. UPDATE itself must never wait on it.
        if (!found || (locks&~0x100ffu) || windows==~0u) {
            io.checkpoint("15B.1 class or inherited flags unavailable");
            return false;
        }
        if (!compatible(bar,io)) return false;
        // R570: PIO has no DMA pushbuffer. valid=0, channelInstance=0.
        if (!call(ctrl(rm::subdevice_id,F::set_pb,56),[](uint8_t* p){rm::put(p+28,0xca7a);}) ||
            !call(alloc(F::display,0xca7a0000,0xca7a,16),[](uint8_t*){})) return false;
        owned=true;
        io.progress("15B.1 allocated FIFO free:",io.read(pio+8));
        if (!f.idle(io)) {
            io.checkpoint("15B.1 display queue not idle after allocation");
            return false;
        }
        return compatible(bar,io) && space(io);
    }
    template<class IO> bool commit(F& f,IO& io,State next,bool restore=false) {
        if (!owned || !f.owned || !f.active || f.pending!=F::none || !f.idle(io) ||
            !F::head_ok(io) || (!restore && !(State::read(io)==current)) ||
            (f.core_put&3) || f.core_put>=F::ring_bytes || !f.core_ring.intact()) return false;
        unsigned cmd[24]{},len=0;
        auto method=[&](unsigned off,unsigned value) {
            cmd[len++]=(1u<<18)|off;
            cmd[len++]=value;
        };
        if (next.bounds!=current.bounds || restore) method(0x2030,next.bounds);
        method(0x2170,next.hi);
        method(0x2178,next.lo);
        method(0x209c,next.control);
        method(0x20a0,next.blend);
        method(0x218,0);
        method(0x21c,0);
        method(0x200,1);
        if (restore) {
            method(0x218,locks);
            method(0x21c,windows);
        }
        auto* p=f.core_ring.words;
        unsigned at=f.core_put/4;
        if (at+len+16>=F::ring_bytes/4) {
            p[at]=0x20000000;
            __asm__ volatile("mfence" ::: "memory");
            if (p[at]!=0x20000000) return false;
            at=0;
        }
        for(unsigned i=0;i<len;++i) p[at+i]=cmd[i];
        __asm__ volatile("mfence" ::: "memory");
        for(unsigned i=0;i<len;++i) if (p[at+i]!=cmd[i]) return false;
        if (!f.idle(io) || !F::head_ok(io)) return false;
        dirty=true;
        f.core_put=4*(at+len);
        io.cursor_put(f.core_put);
        const auto start=io.cycles(),limit=io.cycles_per_ms()*armed.period*3/1000;
        for(unsigned i=0;i<100000 && io.cycles()-start<limit;++i) {
            if (f.core_idle(io) && State::read(io)==next && F::head_ok(io)) {
                if (restore && (io.read(F::core_user+0x218)!=locks ||
                                io.read(F::core_user+0x21c)!=windows)) continue;
                current=next;
                dirty=active=!restore;
                return true;
            }
            if constexpr (requires {io.cursor_rest();}) {
                if (!(i&7)) io.cursor_rest();
            }
            __asm__ volatile("pause");
        }
        io.checkpoint("15B core cursor update unconfirmed");
        return false;
    }
    template<class W,class IO> bool paint(F& f,W& w,IO& io,const uint32_t* sprite) {
        if (!owned || !sprite || f.pending!=F::none) return false;
        const unsigned slot=bank^1;
        auto* p=w.page(image);
        if (!p) return false;
        p+=1024*slot;
        for(unsigned i=0;i<1024;++i) p[i]=sprite[i];
        __asm__ volatile("mfence" ::: "memory");
        for(unsigned i=0;i<1024;++i) if (p[i]!=sprite[i]) return false;
        if (!commit(f,io,saved.enabled(slot))) return false;
        bank=slot;
        ++shapes;
        return true;
    }
    template<class IO> bool stop(F& f,IO& io) {
        if (!dirty) return true;
        if (!commit(f,io,saved,true)) return false;
        io.checkpoint("15B original cursor state restored");
        return true;
    }
};
}
