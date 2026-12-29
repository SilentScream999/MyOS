#pragma once
#include "../src/drivers/gb203_cursor.h"

struct CursorTest : WindowTest {
    using C=gr::CursorPlane;
    unsigned interlocks=0,head_regs[256]{},sprite[2048]{},methods=0,point=0,free=1;
    bool reset=false,stall=false;
    unsigned read(unsigned r) {
        if (r==C::pio+8) return free;
        if (r==F::core_user+0x218) return interlocks;
        if (r==F::core_user+0x21c ||
            r==F::core_user+0x20c || r==F::core_user+0x264) return 0;
        if (r>=C::head && r<C::head+1024 && (r<C::head+0x64 || r>C::head+0x70 || r==C::head+0x68))
            return head_regs[(r-C::head)/4];
        return WindowTest::read(r);
    }
    unsigned operator()(unsigned r) {
        assert(r>=0x682000 && r<0x682400);
        return reset ? 0 : read(r+0x8000);
    }
    unsigned* page(uint64_t p) {
        assert(p==C::image);
        return sprite;
    }
    void cursor_method(unsigned off,unsigned value) {
        if (!(methods++&1)) { assert(off==0x208); point=value; }
        else assert(off==0x200 && !value);
    }
    void cursor_put(unsigned next) {
        unsigned at=core_get/4;
        if (core[at]==0x20000000) at=0;
        assert(next>at*4 && next<4096);
        core_put=next;
        bool update=false;
        while(at<next/4) {
            unsigned off=core[at++]^(1u<<18),v=core[at++];
            if (off==0x200) { assert(v==1 && !interlocks); update=true; }
            else if (off==0x218) { assert(!v || update); interlocks=v; }
            else if (off==0x21c) assert(!v);
            else {
                assert(off==0x2030 || off==0x209c || off==0x20a0 || off==0x2170 || off==0x2178);
                if (!stall) head_regs[(off-0x2000)/4]=v;
            }
        }
        assert(update);
        core_get=next;
    }
};
static void cursor_test(Trace t) {
    using C=gr::CursorPlane;
    using F=gr::FlipChannel;
    static CursorTest io;
    io.head_regs[0x9c/4]=0xe9;
    io.head_regs[0x178/4]=4;
    F f{};
    f.core_owned=f.owned=f.active=true;
    f.core_ring={io.host_pa+4096,io.core};
    f.ring={io.host_pa,io.host};
    unsigned rpc=0;
    auto call=[&](FifoOp op,auto fill) {
        uint8_t a[56]{};
        fill(a);
        if (!rpc++) {
            assert(op.code==F::set_pb && op.bytes==56 && load(a+28)==0xca7a);
            put(a+28,0);
        } else assert(op.code==0xca7a && op.bytes==16 && op.object==0xca7a0000);
        for(auto b:a) assert(!b);
        return true;
    };
    C c{};
    t.requests=0;
    t.caps.classes=0;
    assert(!c.acquire(f,io,io,t,call) && !rpc);
    t.caps.classes=1;
    t.caps.oclass[0]=0xca7a;
    io.interlocks=0x20000;
    assert(!c.acquire(f,io,io,t,call) && !rpc);
    io.interlocks=0x10000;
    io.reset=true;
    assert(!c.acquire(f,io,io,t,call) && !rpc);
    io.reset=false;
    io.head_regs[0x9c/4]|=1u<<31;
    assert(!c.acquire(f,io,io,t,call) && !rpc);
    io.head_regs[0x9c/4]=0xe9;
    assert(c.acquire(f,io,io,t,call) && rpc==2);
    assert(c.move(io,2559,1439) && io.point==((1439u<<16)|2559));
    assert(c.move(io,2559,1439) && io.methods==2);
    assert(c.move(io,-999,-999) && io.point==0xffc0ffc0);
    io.free=0;
    assert(!c.move(io,0,0) && io.methods==4);
    io.free=1;
    unsigned pixels[1024]{};
    for(unsigned i=0;i<140;++i) {
        pixels[396]=0xff000000|i;
        assert(c.paint(f,io,io,pixels) && f.idle(io) && c.active);
        assert(io.sprite[1024*c.bank+396]==pixels[396]);
        assert(io.head_regs[0x9c/4]==0x80c0c0cf && io.head_regs[0x30/4]==1);
        assert(c.move(io,i,22) && io.point==(i|(22<<16)));
    }
    assert(c.stop(f,io) && !c.active && C::State::read(io)==c.saved && f.idle(io));
    assert(io.interlocks==0x10000);
    io.stall=true;
    assert(!c.paint(f,io,io,pixels) && c.dirty);
    io.stall=false;
    assert(c.stop(f,io));
    puts("15B cursor ownership, fallback, hotspot, hide, FIFO timeout, queue wrap and restore passed");
}

static void events_test() {
    namespace d=nvidia::damage;
    static uint32_t src[d::height*d::stride]{},frozen[d::height*d::stride]{};
    auto* previous=d::snapshot;
    d::snapshot=frozen;
    d::Events e{};
    e.enabled=true;
    const auto old=d::sweep;
    d::sweep={};
    for(unsigned i=0;i<15;++i) assert(e.skip(src));
    assert(!e.skip(src) && e.quiet && e.beats==1);
    e.latest={120,100,0,0};
    assert(!e.skip(src) && e.quiet && e.moved && e.only==1);
    src[d::sweep.row*d::stride+9]=1;
    assert(!e.skip(src) && !e.quiet);
    d::sweep=old;
    d::snapshot=previous;
    puts("15C clean suppression, heartbeat, pointer wake and untracked damage audit passed");
}
