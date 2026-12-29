#pragma once
#include "../src/drivers/gb203_flip.h"

// Emulate only window DMA fetch and the notifier. In particular, returning
// GET does not indicate that scanout has changed.
struct WindowTest {
    using F=gr::FlipChannel;
    unsigned regs[1024]{},memory[3][16384]{},count=0,clock=0,stamp=0;
    unsigned blocked=0,updates=0,jumps=0,pending=0;
    static constexpr uint64_t host_pa=0x123450000ULL; // exercise high address bits
    alignas(4096) unsigned host[1024]{},core[1024]{};
    unsigned core_put=0,core_get=0,core_after=0,queues=0;
    unsigned alloc_put=0,reset_format=0,initializations=0;
    void firmware_reset() {
        core_put=regs[0]=F::inherited_put;
        regs[0x22c/4]=0xcf;
        regs[0x654/4]=4;
        regs[0x370/4]=regs[0x374/4]=1;
        regs[0x228/4]=2;
        regs[0x298/4]=regs[0x2a4/4]=regs[0x224/4];
        regs[0x2ec/4]=0x10000;
        regs[0x2f0/4]=0xff;
        regs[0x2f4/4]=0x11;
        reset_format=0xe9;
    }
    bool pinned=false,published=false,changed_mapping=false;
    unsigned expected_interval=1;
    WindowTest() {
        regs[0x224/4]=0x05a00a00;
        regs[0x22c/4]=0xe6;
        regs[0x230/4]=256;
        regs[0x670/4]=5;
    }
    unsigned read(unsigned r) {
        if (r==F::core_user) return core_put;
        if (r==F::core_user+4) return core_get;
        if (r==F::control) return 0;
        if (r==F::control+128) return 15;
        if (r==0x68a064) return 0x05dc0aa0;
        if (r==0x68a06c) return 0x0033006f;
        if (r==0x68a070) return 0x05d30a6f;
        assert(r>=F::user && r<F::user+4096 && !(r&3));
        return regs[(r-F::user)/4];
    }
    unsigned* page(uint64_t p) {
        assert(p==F::instance || p==F::notes);
        return memory[(p-F::instance)/gr::span];
    }
    void checkpoint(const char*){}
    void progress(const char*,unsigned){}
    void display_put(unsigned next) {
        assert(pinned && published && queues==2 && !core_put && !core_get);
        for (auto v:core) assert(!v);
        auto* pb=host;
        unsigned at=regs[0]/4;
        if (pb[at]==0x20000000) { ++jumps; at=0; }
        assert(next<=4096-64);
        auto consume=[&](unsigned method) {
            assert(pb[at++]==((1u<<18)|method));
            regs[method/4]=pb[at++];
        };
        for(unsigned method:{0x650,0x654,0x220,0x658,0x670,0x308}) consume(method);
        if (reset_format && !updates) {
            assert(!regs[0x658/4] && regs[0x670/4]==5 && !regs[0x224/4]);
            for(unsigned method:{0x224,0x228,0x22c,0x230,0x290,0x298,0x2a4,0x2ec,0x2f0,0x2f4})
                consume(method);
            assert(regs[0x224/4]==0x05a00a00 && regs[0x230/4]==256 && regs[0x22c/4]==0xcf);
            assert(regs[0x298/4]==regs[0x224/4] && regs[0x2a4/4]==regs[0x224/4]);
            assert(regs[0x2f0/4]==255 && regs[0x2f4/4]==0x11 && regs[0x2ec/4]==0x10000);
            ++initializations;
        }
        for(unsigned method:{0x370,0x374,0x200}) consume(method);
        assert(!regs[0x370/4]); // UPDATE never waits for core
        if (at*4!=next) {
            assert(regs[0x654/4]==4 && pb[at++]==((1u<<18)|0x370));
            assert(pb[at]==1);
            regs[0x370/4]=pb[at++];
        }
        assert(at*4==next);
        regs[0]=next;
        if (blocked!=4) regs[1]=next;
        const auto addr=(uint64_t(regs[0x658/4])<<32)|regs[0x670/4];
        assert(addr==5 || addr==F::address(0)+5 || addr==F::address(1)+5);
        assert(regs[0x200/4]==1);
        const auto note=(uint64_t(regs[0x650/4])<<32)|regs[0x654/4];
        pending=0;
        if (note&1) {
            assert(note==F::notes+64*(updates%64)+5);
            assert(regs[0x308/4]==(addr==5 ? 1 : expected_interval) && regs[0x374/4]==1);
            pending=(note-F::notes-5)/4+1;
        } else assert((!note || note==4) && addr==5);
        ++updates;
    }
    void advance() {
        if (!pending || blocked==1) return;
        auto* slot=page(F::notes)+pending-1;
        assert(!slot[0] && slot[2]==1 && slot[4]==gr::guard);
        slot[0]=(1u<<30)|(blocked==2?512:0);
        slot[2]=blocked==3 ? stamp : (stamp+=10);
        pending=0;
    }
    uint64_t cycles_per_ms(){return 1000;}
    uint64_t cycles(){advance();return clock+=10;}
    bool rest(unsigned us){clock+=us;return true;}
    unsigned operator()(unsigned r){return r==0x616330 ? clock%1500 : 0;}
    bool setup(F& f,Trace t,unsigned reject=99) {
        unsigned step=0;
        pinned=published=false;
        queues=0;
        F::HostPush ring{host_pa,host},core_ring{host_pa+4096,core};
        auto pin=[&](const F::HostPush& buffer) {
            assert((step==4 && !pinned && !published) || (step==6 && queues==1 && f.core_owned));
            for (auto word:host) assert(!word);
            for (auto word:core) assert(!word);
            if (!buffer.mapped([&](uintptr_t va,uint64_t* pa) {
                assert(va==uintptr_t(step==4?core:host));
                *pa=host_pa+(step==4?4096:0)+(changed_mapping?4096:0);
                return true;
            })) return false;
            pinned=true;
            return true;
        };
        auto call=[&](FifoOp op,auto fill) {
            const unsigned expected[]={F::info,F::set_inst,0x73,0xca70,F::set_pb,0xca7d,F::set_pb,0xca7e};
            assert(step<8 && op.code==expected[step]);
            uint8_t a[56]{};
            assert(op.bytes<=sizeof(a));
            fill(a);
            if (op.code==F::set_pb) {
                assert(pinned && queues<2);
                ++queues;
                published=true;
            }
            if (step++==reject) return false;
            if (op.code==F::info) {
                assert(op.bytes==36);
                put(t.graphics.response+4,1);
                put(t.graphics.response+12,4);
                put(t.graphics.response+32,8);
            } else if (op.code==F::set_inst) {
                assert(op.bytes==24 && wide(a)==F::instance && wide(a+8)==gr::span);
            } else if (op.code==F::set_pb) {
                assert(op.bytes==56 && wide(a+8)==(queues==1?core_ring.pa:ring.pa) && wide(a+16)==4095);
                assert(load(a+28)==(queues==1?0xca7d:0xca7e) && a[36]==1);
                assert(load(a)==1 && load(a+24)==1 && load(a+40)==3 && !load(a+44) && load(a+48)==1);
            } else if (op.code==0xca7d || op.code==0xca7e) {
                assert(op.parent==F::display && op.object==(op.code<<16) && op.bytes==40);
                assert(load(a+32)==1 && !load(a) && !load(a+12));
                if (op.code==0xca7d) core_put=core_after;
                else {
                    if (reset_format) {
                        for (auto& reg:regs) reg=0;
                        regs[0x22c/4]=reset_format;
                        regs[0x670/4]=regs[0x654/4]=4;
                    }
                    regs[0]=alloc_put;
                }
            }
            return true;
        };
        return f.acquire(*this,*this,t,call,ring,core_ring,pin);
    }
};

#include "gb203_cursor_test.h"
static void window_test(Trace t) {
    cursor_test(t);
    events_test();
    using F=WindowTest::F;
    static_assert(!F::HostPush::address_ok(0) && !F::HostPush::address_ok(4097) &&
                  F::HostPush::address_ok((1ULL<<40)-4096) &&
                  !F::HostPush::address_ok(1ULL<<40));
    static WindowTest hw;
    F::HostPush misaligned{WindowTest::host_pa,hw.host+1};
    assert(!misaligned.valid());
    F::HostPush absent{WindowTest::host_pa,nullptr};
    assert(!absent.valid());
    F moved{};
    hw.changed_mapping=true;
    assert(!hw.setup(moved,t) && !hw.pinned && !hw.published && !hw.updates);
    hw.changed_mapping=false;
    hw.host[0]=hw.host[1023]=~0u; // must be cleared before publication
    static WindowTest inherited;
    auto& h=inherited;
    h.regs[0]=0x80000000;
    h.regs[0x654/4]=4;
    h.regs[0x370/4]=h.regs[0x374/4]=1;
    const auto layout=F::Layout::read(h);
    for (auto bad:{0x80000004u,0x40000000u,4u,~0u}) {
        F refused{};
        h.regs[0]=bad;
        assert(!h.setup(refused,t) && !refused.requested && !h.pinned && !h.published);
    }
    h.regs[0]=0x80000000;
    for (auto offset:{0x650,0x654,0x220,0x370,0x374}) {
        F refused{};
        h.regs[offset/4]^=offset==0x654 ? 1 : 2;
        assert(!h.setup(refused,t) && !refused.requested && !h.pinned && !h.published);
        h.regs[offset/4]^=offset==0x654 ? 1 : 2;
    }
    F busy{};
    h.core_get=4;
    assert(!h.setup(busy,t) && !busy.requested);
    h.core_get=0;
    h.core_put=h.core_after=0x80000000;
    assert(!h.setup(busy,t) && busy.core_owned && h.queues==1 && !h.updates);
    h.core_after=0;
    F stuck{};
    h.alloc_put=0x80000000;
    assert(!h.setup(stuck,t) && stuck.owned && !h.updates);
    h.alloc_put=0;
    F live{};
    assert(h.setup(live,t) && live.owned && !h.regs[0]);
    h.regs[0x654/4]=5; // changed after allocation but before first PUT
    assert(!live.post(h,h,F::original) && !h.updates);
    h.regs[0x654/4]=4;
    h.host[1023]=1;
    assert(!live.post(h,h,F::original) && !live.dirty && !h.updates);
    h.host[1023]=0;
    for(unsigned bank:{F::original,0u,1u}) {
        assert(live.post(h,h,bank) && live.retire(h,h,h,false));
    }
    assert(live.restore(h,h,h) && layout==F::Layout::read(h));
    for(unsigned i=0;i<130;++i)
        assert(live.post(h,h,i%2) && live.retire(h,h,h,true));
    assert(live.restore(h,h,h) && layout==F::Layout::read(h));
    assert(h.jumps==2 && h.updates==137 && live.confirmed==135);
    puts("12E.2 firmware WIN0, R570 subdevice, stuck PUT, disabled notifier, coherent queue guard and core interlock restore passed");
    for(unsigned i=0;i<8;++i) {
        F refused{};
        assert(!hw.setup(refused,t,i) && !refused.owned && !hw.updates);
        assert(hw.pinned==(i>=4) && hw.published==(i>=4));
        assert(!refused.post(hw,hw,0));
    }
    // A rejected CA7E can use the existing console only after fresh
    // readback from RM, the raster and the physical scanout.
    F refused{};
    assert(!hw.setup(refused,t,7) && refused.core_owned && !refused.owned);
    struct Recovery {
        WindowTest* device=&hw;
        unsigned raster=0,words[gr::span/4]{};
        bool bad=false;
        void checkpoint(const char*){}
        bool expired(){return false;}
        uint64_t cycles(){return raster;}
        uint64_t cycles_per_ms(){return 1000;}
        void progress(const char*,unsigned){}
        unsigned operator()(unsigned r) {
            if (r==0x616330) return (raster+=40)%1500;
            if (r==0x616334) return 0;
            return hw.read(r);
        }
        unsigned read(unsigned r){return device->read(r);}
        unsigned* page(uint64_t base) {
            assert(base<vram::console_end);
            for(unsigned y=0;y<4;++y)
                for(unsigned x=0;x<gr::frame_width;++x)
                    words[y*gr::frame_stride+x]=gr::pixel((4*(base/gr::span)+y)*gr::frame_width+x,vram::frames);
            if(bad) words[0]^=1;
            return words;
        }
    };
    static Recovery test;
    auto sim=t;
    sim.replies=sim.requests;
    bool liveness=true;
    auto recover=[&] {
        return refused.verify_fallback(test,test,test,sim,[&](FifoOp op,auto) {
            assert(op.code==F::info);
            put(sim.graphics.response+4,1);
            put(sim.graphics.response+12,4);
            put(sim.graphics.response+32,8);
            return liveness;
        },[]{return true;});
    };
    assert(recover());
    test.bad=true; assert(!recover()); test.bad=false;
    liveness=false; assert(!recover()); liveness=true;
    sim.graphics.pending=true; assert(!recover()); sim.graphics.pending=false;
    hw.regs[0x670/4]=0; assert(!recover()); hw.regs[0x670/4]=5;
    refused.sent=1; assert(!recover());
    puts("12E.2 CA7D before CA7E, separate queues, no core writes and verified pre-PUT fallback passed");
    puts("12E.2 coherent PCI queue ABI, pointer bounds, remap refusal and pin retention on lost replies passed");
    static WindowTest reset;
    for(unsigned issue=0;issue<7;++issue) {
        reset=WindowTest{};
        reset.firmware_reset();
        if (issue==1) reset.reset_format=0xe6;
        if (issue==2) reset.regs[0x298/4]=1;
        if (issue==3) reset.regs[0x2f4/4]=0x99;
        auto before=F::Layout::read(reset);
        F channel{};
        if (issue>=1 && issue<=3) {
            assert(!reset.setup(channel,t) && !reset.updates);
            assert(channel.requested==(issue==1));
            continue;
        }
        assert(reset.setup(channel,t) && channel.needs_image && channel.free_bank()==F::none);
        assert(!channel.post(reset,reset,0) && !channel.post(reset,reset,F::original,true));
        assert(!channel.restore(reset,reset,reset) && !reset.updates);
        reset.regs[0x228/4]=1;
        assert(!channel.post(reset,reset,F::original) && !reset.updates);
        reset.regs[0x228/4]=0;
        if (issue==4) reset.blocked=1;
        assert(channel.post(reset,reset,F::original) && channel.put==152);
        if (issue==5) reset.regs[0x230/4]=0;
        if (issue==4 || issue==5) {
            assert(!channel.retire(reset,reset,reset,false) && channel.failed);
            assert(!channel.post(reset,reset,0) && !channel.restore(reset,reset,reset));
            assert(reset.updates==1);
            continue;
        }
        assert(channel.retire(reset,reset,reset,false) && !channel.post(reset,reset,0));
        test.device=&reset;
        test.bad=issue==6;
        const bool verified=channel.verify_origin(test,test,test,[]{return true;});
        if (test.bad) {
            assert(!verified && !channel.post(reset,reset,0));
            assert(channel.restore(reset,reset,reset));
            continue;
        }
        assert(verified && channel.free_bank()==0);
        reset.regs[0x22c/4]^=1;
        assert(!channel.post(reset,reset,0) && reset.updates==1);
        reset.regs[0x22c/4]^=1;
        for (unsigned pass=0;pass<2;++pass) {
            for(unsigned bank:{0u,1u})
                assert(channel.post(reset,reset,bank) && channel.retire(reset,reset,reset,false));
            assert(channel.restore(reset,reset,reset) && F::Layout::read(reset)==before);
        }
        assert(reset.initializations==1 && reset.updates==9);
    }
    puts("12E.2 CA7E reset, original-only image setup, geometry, blending, two blanks, samples and restore passed");
    F f{};
    hw.regs[1]=4;
    assert(!hw.setup(f,t));
    hw.regs[1]=0;
    hw.regs[0x670/4]=0;
    assert(!hw.setup(f,t));
    hw.regs[0x670/4]=5;
    assert(hw.setup(f,t));
    for(unsigned i=0;i<150;++i) {
        assert(f.free_bank()==i%2 && f.post(hw,hw,i%2));
        assert(f.free_bank()==F::none && !f.post(hw,hw,1-i%2));
        assert(f.retire(hw,hw,hw,true) && !f.post(hw,hw,i%2));
    }
    assert(f.confirmed==150 && f.wraps==2 && hw.jumps==2);
    assert(f.restore(hw,hw,hw) && !f.dirty && f.front==F::original);
    for (unsigned y=0;y<1500;++y) assert(F::wait_us(y)<=1000);
    assert(F::wait_us(300)==1000 && F::wait_us(1491)==0 && F::wait_us(50)==60);
    hw.expected_interval=0;
    f.active=f.firmware_interval=true;
    assert(f.post(hw,hw,0) && f.retire(hw,hw,hw,true));
    assert(!hw.regs[0x308/4]);
    assert(f.restore(hw,hw,hw) && !hw.regs[0x308/4]);
    hw.expected_interval=1;
    for(unsigned issue:{1,2,3,4}) {
        hw.blocked=issue;
        assert(f.post(hw,hw,0) && !f.retire(hw,hw,hw,true));
        assert(f.failed && !f.post(hw,hw,1));
        if (issue==4) {
            assert(!f.restore(hw,hw,hw));
            hw.regs[1]=hw.regs[0];
        }
        hw.blocked=0;
        assert(f.restore(hw,hw,hw) && !f.post(hw,hw,1));
        f.failed=false;
    }
    puts("12E.2 CA7E allocation, DMA wraps, missing, tearing and stale notifications, stalled GET and restoration passed");
}
