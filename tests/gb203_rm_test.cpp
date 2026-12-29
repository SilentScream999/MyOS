#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "../src/drivers/gb203_rm.h"
#include "../src/drivers/gb203_vram.h"
#include "../src/drivers/gb203_present.h"
#include "../src/drivers/gb203_live.h"

using namespace nvidia;
using namespace nvidia::rm;
static fw::BootBlock b{};
static void message(unsigned slot,unsigned fn,unsigned size=32) {
    auto* p=entry(b.status,slot);
    put(p+40,(size+48+4095)/4096);
    put(p+48,version);
    put(p+52,signature);
    put(p+56,size);
    put(p+60,fn);
    put(p+64,0);
}
struct Clock {
    unsigned limit=5000;
    bool expired() const { return waits>=limit; }
    void progress(const char*,unsigned) {}
    unsigned waits=0;
    bool delayed=false;
    unsigned bad=0;
    void notify() {
        const unsigned idx=b.command.header.write-1;
        assert(idx>=2 && idx<=26);
        auto* cmd=entry(b.command,idx);
        assert(load(cmd+36)==idx && load(cmd+72)==idx-2);
        if (idx>=18) {
            assert(load(cmd+80)==0xc1d00000);
            if (idx==18) {
                assert(load(cmd+60)==76 && load(cmd+84)==0x5d1d0000 && load(cmd+88)==0x20802a08);
                assert(load(cmd+96)==4 && !load(cmd+104));
            } else if (idx==19) {
                assert(load(cmd+60)==103 && load(cmd+84)==0xde1d0000 && load(cmd+88)==0xa06c0001);
                assert(load(cmd+92)==0xa06c && load(cmd+100)==20);
                assert(load(cmd+120)==0x90f10000 && load(cmd+124)==13);
            } else if (idx==20) {
                assert(load(cmd+60)==103 && load(cmd+84)==0xa06c0001 && load(cmd+88)==0xf1f00001);
                assert(load(cmd+92)==0xca6f && load(cmd+100)==368);
                auto* v=cmd+112;
                assert(wide(v+8)==0x200010000 && load(v+16)==512 && load(v+20)==0x2001c0);
                // The group above owns the VA space. A grouped CA6F must
                // leave both hContextShare and hVASpace unset for legacy mode.
                assert(load(v+24)==0 && load(v+28)==0);
                assert(load(v+128)==13 && load(v+244)==20);
                assert(wide(v+144)==0x3e45e0000 && wide(v+152)==4096);
                assert(wide(v+168)==0x3e45e1200 && wide(v+176)==512);
                assert(wide(v+192)==0x3e45e0000 && wide(v+200)==512);
                assert(wide(v+216)==0x24000000 && wide(v+224)==0x4000 && load(v+232)==1);
            } else if (idx==22) {
                assert(load(cmd+60)==76 && load(cmd+84)==0xf1f00001 && load(cmd+88)==0xc36f0108);
                assert(load(cmd+96)==4 && !load(cmd+104));
            } else if (idx==23) {
                assert(load(cmd+60)==76 && load(cmd+84)==0x5d1d0000 && load(cmd+88)==0x20800179);
                assert(load(cmd+96)==1008 && load(cmd+104)==13 && !load(cmd+108));
                assert(load(cmd+440)==UINT32_MAX && load(cmd+776)==UINT32_MAX);
            } else if (idx==24) {
                assert(load(cmd+60)==76 && load(cmd+84)==0x5d1d0000 && load(cmd+88)==0x20801112);
                assert(load(cmd+96)==3212 && !load(cmd+104));
            } else if (idx>=25) {
                assert(load(cmd+60)==76 && load(cmd+84)==0xf1f00001 && load(cmd+88)==0xa06f0103);
                assert(load(cmd+96)==2 && load(cmd+104)==(idx==25));
            } else {
                assert(load(cmd+60)==76 && load(cmd+84)==0xf1f00001 && load(cmd+88)==0xa06f0104);
                assert(load(cmd+96)==4 && load(cmd+104)==13);
            }
        } else if (idx>=15) {
            assert(load(cmd+80)==0xc1d00000);
            if (idx==15) {
                assert(load(cmd+60)==103 && load(cmd+56)==112 && load(cmd+84)==0xde1d0000);
                assert(load(cmd+88)==0x90f10000 && load(cmd+92)==0x90f1 && load(cmd+100)==48);
                assert(!load(cmd+112) && load(cmd+116)==8);
            } else if (idx==16) {
                assert(load(cmd+60)==76 && load(cmd+84)==0x90f10000 && load(cmd+88)==0x90f10106);
                assert(load(cmd+96)==184 && wide(cmd+112)==0x20000000 && wide(cmd+120)==0x100000000);
                assert(wide(cmd+128)==0x11fffffff && load(cmd+136)==4);
                for (unsigned i=0;i<4;++i) {
                    auto* l=cmd+144+24*i;
                    assert(wide(l)==0x3e4600000ULL+i*4096 && wide(l+8)==(i ? 4096 : 16));
                    assert(load(l+16)==1 && l[20]==56-i*9);
                }
            } else {
                assert(load(cmd+60)==76 && load(cmd+84)==0xde1d0000 && load(cmd+88)==0x801813);
                assert(load(cmd+96)==32 && wide(cmd+104)==0x3e4600000ULL);
                assert(load(cmd+112)==2 && !load(cmd+116) && load(cmd+120)==0x90f10000);
            }
        } else if (idx>=11) {
            constexpr unsigned ids[]={0x20801701,0x20800170,0x20801303,0x800292};
            constexpr unsigned sizes[]={16,340,460,404};
            assert(load(cmd+60)==76 && load(cmd+56)==56+sizes[idx-11]);
            assert(load(cmd+80)==0xc1d00000 && load(cmd+84)==(idx==14 ? 0xde1d0000u : 0x5d1d0000u));
            assert(load(cmd+88)==ids[idx-11] && !load(cmd+92) && load(cmd+96)==sizes[idx-11]);
            assert(!load(cmd+100));
            if (idx==13) assert(load(cmd+104)==4 && load(cmd+108)==4 && load(cmd+116)==7 &&
                                load(cmd+124)==11 && load(cmd+132)==13);
        } else if (idx==5) {
            assert(load(cmd+60)==103 && load(cmd+56)==184);
            for (unsigned i:{80u,84u,88u,112u}) assert(load(cmd+i)==0xc1d00000);
            assert(!load(cmd+92) && !load(cmd+96) && load(cmd+100)==120);
            assert(!load(cmd+104) && !load(cmd+108) && load(cmd+116)==UINT32_MAX);
            for (unsigned i=120;i<4096;++i) assert(!cmd[i]);
        } else if (idx==7 || idx==9) {
            const bool dev=idx==7;
            assert(load(cmd+60)==103 && load(cmd+56)==(dev ? 120u : 68u));
            assert(load(cmd+80)==0xc1d00000 && load(cmd+84)==(dev ? 0xc1d00000 : 0xde1d0000));
            assert(load(cmd+88)==(dev ? 0xde1d0000 : 0x5d1d0000));
            assert(load(cmd+92)==(dev ? 0x80 : 0x2080) && load(cmd+100)==(dev ? 56 : 4));
            for (unsigned i=96;i<4096;i+=4)
                if (i!=100) assert(load(cmd+i)==(dev && i==116 ? 0xc1d00000 : 0));
        } else assert(load(cmd+60)==65 && load(cmd+56)==1688);
        uint32_t sum=0;
        for (unsigned i=0;i<4096;i+=4) sum^=load(cmd+i);
        assert(!sum);
        if (bad==3) return;
        auto& q=b.status.header;
        q.read=idx+1;
        message(q.write,0x100c);
        q.write=(q.write+1)%slots;
        if (idx>=11) {
            auto* r=entry(b.status,q.write);
            memcpy(r,cmd,4096);
            put(r+64,0); put(r+68,0);
            auto* v=r+104;
            if (idx==11) {put(v,0x30); put(v+4,3); put(v+8,1); v[12]=2;}
            if (idx==12) {put(v,2); put(v+4,1); put(v+8,9);}
            if (idx==13) put(v+24,256);
            if (idx==14) {put(v,1); put(v+4,0x1234);}
            if (idx==18) put(v,0x4000);
            if (idx==22) put(v,1); // Phase 7B returned only the channel vector
            if (idx==23) { put(v+336,0xd03400); put(v+672,13); if (bad==14) put(v,12); }
            if (idx==24) {
                put(v+4,bad==15 ? 33 : 2);
                auto* e=v+112;
                put(e+12,13); put(e+44,0xd03400); put(e+56,0xc1a000);
                put(e+16,0x45); put(e+64,9); put(e+80,1);
            }
            if (bad==1) put(r+84,0);
            if (bad==2) put(r+72,0);
            if (bad==4) put(r+88,0);
            if (bad==5) put(r+96,0);
            if (bad==6) put(r+56,55);
            if (bad==7) put(r+(load(cmd+60)==103 ? 96 : 92),0x56);
            if (bad==8) put(v,101);
            if (bad==9) put(v+4,99);
            if (bad==10) put(r+60,65);
            if (bad==13) { put(r+64,0x1f); put(r+68,0x1f); }
            q.write=(q.write+1)%slots;
            return;
        }
        if (idx==5 || idx==7 || idx==9) {
            message(q.write,bad==8 ? 65 : 103,bad==7 ? 63 : load(cmd+56));
            auto* r=entry(b.status,q.write);
            memcpy(r+80,cmd+80,load(cmd+56)-32);
            put(r+72,bad==6 ? 1 : idx-2);
            if (bad==5) put(r+88,0);
            if (bad==9) put(r+96,13);
            if (bad==10) put(r+84,0);
            if (bad==11) put(r+92,0xffff);
            if (bad==12) put(r+100,0);
            q.write=(q.write+1)%slots;
            return;
        }
        message(q.write,65,bad==1 ? 32 : 1688);
        auto* p=entry(b.status,q.write);
        put(p+72,bad==2 ? 12 : idx-2);
        put(p+80+344,bad==4 ? 17 : 2);
        put(p+80+352+48,0x1680000,8);
        put(p+80+352+48+8,0x3eaffffffULL,8);
        put(p+80+352+48+16,0x10000,8);
        p[80+352+48+30]=1;
        put(p+80+1224,0x400000000ULL,8);
        put(p+80+1240,256);
        put(p+80+1536,0xabcde000u,8);
        q.write=(q.write+1)%slots;
    }
    void delay() {
        if (++waits==4 && delayed) b.status.header.write=1;
    }
};

struct Window {
    uint32_t words[32768]{};
    uint32_t state[16384]{},fifo[16384]{};
    uint32_t* page(uint64_t p) {
        if (p==0x3e45e0000ULL) return state;
        if (p==0x3e45f0000ULL) return fifo;
        assert(p==0x3e4600000ULL || p==0x3e4610000ULL);
        return words+(p-0x3e4600000ULL)/4;
    }
};
static void live_test(Trace t, Window& queue, uint32_t* desktop) {
    auto caps=t.caps;
    caps.engines=1; caps.engine[0]=1;
    caps.classes=2; caps.oclass[0]=0xce97; caps.oclass[1]=0xcec0;
    auto gr=live::discover(caps);
    assert(gr.graphics && gr.three_d && gr.compute);
    caps.classes=1;
    assert(!live::discover(caps).compute);
    caps.classes=101;
    assert(!live::discover(caps).graphics);

    struct Device : Clock {
        Window* w;
        uint32_t upload[524288],screen[1440*4096],last[1440*4096];
        bool lose=false,corrupt=false;
        unsigned rings=0,queued=0,prepared=0;
        uint64_t cycles_per_ms() { return 3000000; }
        uint64_t cycles() { return uint64_t(waits)*3000000; }
        uint32_t* page(uint64_t addr) {
            assert(!(addr&65535));
            // The simulated engine only consumes the packet when the CPU
            // checks its fence. Any earlier staging must use the other bank.
            if (queued && addr>=0x3e43c0000 && addr<0x3e45c0000) {
                assert((addr<0x3e44c0000)!=(queued%2!=0));
                ++prepared;
            }
            if (queued && addr==0x3e4610000) {
                finish(queued);
                queued=0;
            }
            if (addr<0x1680000) return screen+addr/4;
            if (addr>=0x3e44c0000 && addr<0x3e45c0000) return upload+(addr-0x3e44c0000)/4;
            if (addr>=0x3e43c0000 && addr<0x3e44c0000) return upload+262144+(addr-0x3e43c0000)/4;
            return w->page(addr);
        }
        void doorbell(unsigned bell) {
            const unsigned step=24+rings++;
            assert(bell==0x400d0001 && w->state[0x128c/4]==(step+1)%512);
            assert(w->fifo[step%512*2]==0x11000+(step%480)*128 && w->fifo[step%512*2+1]==(16<<10|2));
            auto* p=w->fifo+1024+(step%480)*32;
            assert(p[0]==0x20030090 && p[1]==2 && p[2]==32768 && p[3]==0x8c000000+step);
            assert(p[4]==0x20040100 && p[5]==2 && p[6]==(step%2 ? 0x1a00000 : 0x40000) && p[7]==2);
            assert(p[9]==0x20040104 && p[10]==p[12] && p[11]==16384 && p[13]<=80);
            assert(p[14]==0x200100c0 && p[15]==0x38e);
            unsigned dest=(p[8]-0x200000)/4;
            assert(dest%4096+p[12]/4<=2560 && dest/4096+p[13]<=1440);
            if (lose) return;
            assert(!queued);
            queued=step;
        }
        void finish(unsigned step) {
            auto* p=w->fifo+1024+(step%480)*32;
            unsigned dest=(p[8]-0x200000)/4;
            for (unsigned y=0;y<p[13];++y)
                memcpy(screen+dest+y*4096,upload+(step%2)*262144+y*p[10]/4,p[12]);
            if (corrupt) screen[dest]^=1;
            w->words[16384+8192]=p[3];
        }
    };
    static Device d{};
    d.w=&queue;
    live::Desktop state{};
    auto submit=[&]() {
        return state.present(t,d,d,[](const char*) { return true; },[] { return true; },desktop,d.last);
    };
    for (unsigned i=0;i<4096*1440;++i) desktop[i]=i+1;
    assert(submit() && d.rings==8 && state.initial==640);
    assert(submit() && d.rings==16 && state.initial==1280);
    assert(submit() && state.peak_jobs==8 && state.batches==3);
    assert(state.initial==1440 && state.bytes==1440*2560*4 && submit() && d.rings==18);
    for (unsigned i=0;i<4096*1440;++i) assert(d.screen[i]==(i%4096<2560 ? i+1 : 0));
    desktop[4095]^=1;
    assert(submit() && d.rings==18);
    damage::Rows changes{},out{};
    changes.add(1,3,0);
    changes.add(0,2,0);
    changes.add(2559,4096,1439);
    changes.add(2560,4096,2);
    changes.add(0,1,1440);
    assert(changes.publish(out,d.screen,desktop)==16);
    assert(!changes.right[0] && out.left[0]==0 && out.right[0]==3 && !out.right[2]);
    desktop[1]^=1;
    desktop[1440*4096-1537]^=1;
    auto partial=[&](damage::Rows& rows) {
        return state.present(t,d,d,[](const char*) { return true; },[] { return true; },desktop,d.last,&rows);
    };
    assert(partial(changes) && d.rings==18);
    assert(partial(out) && state.updates==2 && d.rings==20 && state.batches==4);
    assert(d.screen[1]==desktop[1] && d.screen[1440*4096-1537]==desktop[1440*4096-1537]);
    for (unsigned y=0;y<79;++y) desktop[y*4096+3+y*23]^=1;
    assert(submit() && state.updates==3 && submit() && d.rings==21);
    // Cross both the 480-packet and 512-descriptor boundaries twice.
    state.cursor=0;
    for (unsigned round=0;round<140;++round) {
        for (unsigned y=0;y<640;++y) desktop[y*4096+32]^=1;
        const auto before=d.rings;
        assert(submit() && d.rings==before+8);
        assert(d.screen[639*4096+32]==desktop[639*4096+32]);
    }
    assert(t.channel.verified_entries==1165 && state.overlaps>900 && d.prepared>900 && !d.queued);
    const unsigned next=t.channel.verified_entries%512;
    desktop[0]^=1;
    queue.fifo[2*next]^=128;
    assert(!submit() && d.rings==1141);
    queue.fifo[2*next]^=128;
    queue.state[0x128c/4]^=1;
    assert(!submit() && d.rings==1141);
    queue.state[0x128c/4]^=1;
    const auto saved=t;
    t.channel.verified_entries=channel::limit;
    assert(!submit() && d.rings==1141);
    t=saved;
    auto copy=queue;
    d.corrupt=true;
    assert(!submit() && d.last[0]!=desktop[0] && state.updates==1123);
    d.corrupt=false;
    d.lose=true;
    d.w=&copy;
    --d.rings;
    assert(!submit() && d.last[0]!=desktop[0] && state.updates==1123);
}
static void display_test(const Trace& baseline,Window& initial) {
    static uint32_t desktop[0x1680000/4];
    static present::Strip strip;
    struct Pages {
        Window* w;
        uint32_t image[16384],backup[16384],screen[131072];
        uint32_t* page(uint64_t addr) {
            if (addr==0x3e45d0000) return image;
            if (addr==0x3e45c0000) return backup;
            if (addr>=0xb00000 && addr<0xb80000 && !(addr&65535))
                return screen+(addr-0xb00000)/4;
            return w->page(addr);
        }
    };
    static Pages pages;
    struct Device : Clock {
        Pages* mem;
        unsigned mode,rings=0,holds=0;
        void checkpoint(const char*) {}
        uint64_t cycles_per_ms() { return 3000000; }
        uint64_t cycles() { return uint64_t(waits)*3000000; }
        void hold_strip() {
            assert(mem->screen[1088]==0xffffffff && mem->screen[3*4096+1092]==0xffff3344);
            ++holds;
        }
        void doorbell(unsigned bell) {
            auto* w=mem->w;
            unsigned step=22+rings++;
            assert(step<24 && bell==0x400d0001 && w->state[0x128c/4]==step+1);
            assert(w->fifo[step*2]==0x11000+step*128 && w->fifo[step*2+1]==(16<<10|2));
            unsigned expected[]={0x20030090,2,0x8000,0x8a000001+step-22,
                0x20040100,2,step==22 ? 0x20000u : 0x30000u,2,0xd01100,
                0x20040104,1536,16384,1536,32,0x200100c0,0x38e};
            assert(!memcmp(w->fifo+1024+step*32,expected,sizeof(expected)));
            if (mode==3 && step==23) return; // lost restore completion
            for (unsigned y=0;y<32;++y)
                memcpy(mem->screen+4096*y+1088,(step==22 ? mem->image : mem->backup)+384*y,1536);
            if (mode==2) mem->screen[4000]^=1; // padding corruption
            if (mode==4 && step==22) mem->backup[0]^=1;
            w->words[16384+8192]=expected[3];
        }
    };
    for (unsigned mode=0;mode<7;++mode) {
        auto trial=baseline;
        auto buffers=initial;
        pages.w=&buffers;
        strip.captured=strip.dirty=strip.drawn=strip.restored=false;
        for (unsigned i=0;i<131072;++i) desktop[0xb00000/4+i]=pages.screen[i]=i^0x12345678;
        assert(!strip.capture(desktop,2560,1440,10240,32));
        assert(strip.capture(desktop,2560,1440,16384,32));
        if (mode==1) pages.screen[0]^=1;
        if (mode==5) buffers.words[20512/4]^=65536;
        Device io{}; io.mode=mode; io.mem=&pages;
        bool result=strip.run(trial,io,pages,[](const char*) { return true; },[&] {return mode!=6;});
        assert(result==(mode==0));
        constexpr unsigned counts[]={2,0,1,2,1,0,0};
        assert(io.rings==counts[mode]);
        if (!mode) assert(io.holds==1 && strip.restored && !strip.dirty && trial.channel.verified_entries==24);
        if (mode>=2 && mode<=4) assert(strip.dirty && strip.compare(pages,false,true));
        if (mode!=1) assert(!memcmp(pages.screen,desktop+0xb00000/4,sizeof(pages.screen)));
        if (!mode) live_test(trial,buffers,desktop);
    }
}
static void copy_test(Trace t,Window& w) {
    struct Device : Clock {
        void checkpoint(const char*) {}
        Window* mem;
        unsigned mode,rings=0,clock=0;
        uint64_t cycles_per_ms() { return 3000000; }
        uint64_t cycles() { return uint64_t(clock++)*1500000; }
        void doorbell(unsigned token) {
            assert(token==0x400d0001 && ++rings<=22 && mem->state[0x128c/4]==rings);
            assert(mem->fifo[0]==0x11000 && mem->fifo[1]==(6<<10|2));
            const unsigned marker[]={0x20050017,0x9000,2,0x71ca6f01,0,1};
            assert(!memcmp(mem->fifo+1024,marker,sizeof(marker)));
            auto* page=mem->words+16384;
            if (rings==1) {
                assert(!mem->fifo[2] && !mem->fifo[3] && !mem->fifo[1056]);
                if (mode!=6) page[9216]=0x71ca6f01;
                if (mode==10) page[4096]^=1;
                if (mode==11) mem->state[0x128c/4]=0;
                return;
            }
            if (rings>2) {
                // Decode actual command words independently of the driver plan.
                const unsigned step=rings-1;
                assert(mem->fifo[2*step]==0x11000+step*128);
                const unsigned hi=mem->fifo[2*step+1],n=hi>>10;
                assert((hi&1023)==2 && n<=32);
                auto* pb=mem->fifo+1024+32*step;
                unsigned regs[512]{};
                for (unsigned j=0;j<n;) {
                    const unsigned h=pb[j++],len=(h>>16)&0x1fff,idx=h&0xffff;
                    assert((h>>29)==1 && len && j+len<=n && idx+len<=512);
                    for (unsigned k=0;k<len;++k) regs[idx+k]=pb[j++];
                }
                auto r=[&](unsigned addr){return regs[addr/4];};
                assert(r(0x240)==2 && r(0x244)==32768 && r(0x248)==0x7b203ace + step - 1);
                const unsigned launch=r(0x300);
                const bool fill=launch&1024,multi=launch&512;
                assert((launch&~0x600)==0x18e && r(0x408)==2);
                assert(fill==(step>=20) && multi==(step==18 || step==19 || step==21));
                const unsigned width=r(0x418)*(fill ? 4 : 1),rows=multi ? r(0x41c) : 1;
                assert(width && rows && width<=24576 && rows<=24);
                if (step<18) assert(width==24576 && r(0x40c)==39936 && r(0x404)==1024+(step-2)*256);
                if (step==18) assert(width==512 && rows==24 && r(0x410)==768 && r(0x414)==640);
                if (step==19) assert(width==256 && rows==16 && r(0x410)==384 && r(0x414)==832);
                if (fill) {
                    assert(r(0x708)==0x30005 && r(0x704)==(step==20 ? 0xff2357ac : 0xffe83d71));
                    assert(width==(step==20 ? 4096 : 320) && rows==(step==20 ? 1 : 20));
                } else assert(r(0x400)==2);
                for (unsigned y=0;y<rows;++y) {
                    const unsigned in=r(0x404)+y*r(0x410),out=r(0x40c)+y*r(0x414);
                    assert(out>=39936 && out+width<=65536 && in+width<=32768);
                    if (fill) {
                        for (unsigned k=0;k<width/4;++k) page[out/4+k]=r(0x704);
                    } else memcpy(page+out/4,page+in/4,width);
                }
                if (mode==14 && step==7) return; // previous completion still visible
                if (mode==15 && step==18) page[(40000+width)/4]^=1;
                if (mode==16 && step==21) page[r(0x40c)/4]^=1;
                page[8192]=r(0x248);
                return;
            }
            assert(mem->fifo[2]==0x11080 && mem->fifo[3]==(15<<10|2));
            const unsigned expected[]={0x20010000,0xcab5,0x20030090,2,0x8000,0x7b203ace,
                0x20040100,2,0x1000,2,0x4000,0x20010106,4096,0x200100c0,0x18e};
            assert(!memcmp(mem->fifo+1056,expected,sizeof(expected)));
            if (mode!=1) memcpy(page+4096,page+1024,4096);
            if (mode!=2) page[8192]=0x7b203ace;
            if (mode==3) page[4095]^=1;
        }
    };
    // Replay the observed 7B.2 route. No configuration read at 0xd03404.
    const auto offset=channel::channel_register(t.channel);
    assert(offset==0xc1a004);
    for (auto field : {&Channel::engine,&Channel::runlist,&Channel::pri_base,
                       &Channel::chram,&Channel::pbdma,&Channel::mmu_fault_id,&Channel::token}) {
        auto other=t.channel;
        other.*field^=1;
        assert(!channel::channel_register(other));
    }
    struct Logger : Clock {
        unsigned errors=0;
        void checkpoint(const char*) { ++errors; }
    } log;
    unsigned reads=0;
    auto bar=[&](unsigned address) {
        assert(address==offset && reads<4);
        constexpr unsigned values[]={0,0x102,0x10f0,0xbadf4100};
        return values[reads++];
    };
    channel::ChannelSamples samples{};
    samples.read(bar,log,"missing");
    assert(!reads);
    samples.offset=offset;
    for (unsigned n=0;n<5;++n) samples.read(bar,log,"test");
    assert(reads==4 && log.errors==1 && !samples.offset);
    assert(samples.seen==0x11f2 && samples.count==3);
    samples.report(log);
    assert(!samples.active() && !samples.disabled());
    Device timer{};
    unsigned state=0x108; // 7B.3 pending and busy, enable clear
    auto status=[&](unsigned address) { assert(address==offset); return state; };
    channel::ChannelSamples gate{offset};
    assert(!gate.confirm(status,timer,true) && gate.count==5);
    state=2;
    assert(gate.confirm(status,timer,true));
    assert(!gate.confirm(status,timer,false));
    state=0;
    assert(gate.confirm(status,timer,false) && !gate.active());
    for (unsigned fault : {0x10u,0x20u,0x1000u,0xffffffffu}) {
        channel::ChannelSamples rejected{offset};
        state=2|fault;
        assert(!rejected.confirm(status,timer,true));
    }
    for (unsigned mode=0;mode<17;++mode) {
        auto trial=t;
        auto memory=w;
        Device dev{};
        dev.mem=&memory; dev.mode=mode;
        if (mode==4) memory.state[0x128c/4]=1;
        if (mode==5) trial.channel.token=UINT32_MAX;
        if (mode==7) trial.channel.runlist=127;
        if (mode==8) trial.channel.token=0x40050001;
        if (mode==9) trial.channel.pri_base=UINT32_MAX;
        auto enabled=[&](const char*) { return mode!=12 && !(mode==13 && trial.channel.marker_seen); };
        assert(channel::run_suite(trial,dev,memory,enabled)==(mode==0));
        assert(!channel::run_suite(trial,dev,memory,enabled));
        constexpr unsigned expected_rings[]={22,2,2,2,0,0,1,0,0,0,1,1,0,1,8,19,22};
        assert(dev.rings==expected_rings[mode]);
        if (!mode) { assert(trial.channel.verified_entries==22); display_test(trial,memory); }
        if (mode>=14) assert(trial.channel.verified_entries==dev.rings-1);
        assert(trial.channel.copy_sent==(mode<4 || mode>=14));
        assert(trial.channel.marker_seen==(mode<4 || mode>=13));
        if (mode==12 || mode==13) assert(memory.state[0x128c/4]==dev.rings);
        if (mode==6) assert(dev.clock==1002);
        if (mode==2) assert(dev.clock==1005);
    }
}
#include "gb203_gr_test.h"
static void memory_test(Trace t) {
    auto& s=t.info;
    s={5,0,0x3faf00000ULL,0x3ea696000ULL,0x3ea8a2000ULL,0x3ea900000ULL,0x3f9200000ULL,1};
    const uint64_t edges[]={0,0x1680000,0x3e4630000,0x3ea8a0000,0x3ea900000,0x3faf00000};
    for (unsigned i=0;i<5;++i)
        s.region[i]={edges[i],edges[i+1]-1,i==1 ? 0 : edges[i+1]-edges[i],0,1,1};
    t.caps.arch=0x1b0; t.caps.impl=3; t.caps.revision=0xa1;
    assert(!vram::reserve(t));
    t.caps.oclass[0]=0x90f1;
    auto unsafe=t;
    unsafe.info.region[1].reserved=1;
    assert(!vram::reserve(unsafe));
    unsafe=t; unsafe.info.region[1].protected_memory=1;
    assert(!vram::reserve(unsafe));
    unsafe=t; --unsafe.info.region[2].base;
    assert(!vram::reserve(unsafe));
    unsafe=t; unsafe.info.region[1].iso=0;
    assert(!vram::reserve(unsafe));
    assert(vram::reserve(t) && !vram::reserve(t));
    graphics_test(t);
    Window w{};
    assert(vram::check(t,w,true));
    auto* p=reinterpret_cast<uint8_t*>(w.words);
    assert(wide(p)==0x3e4601012ULL && wide(p+12288+8*16)==0x3e4604012ULL);
    assert(!wide(p+12288+64) && wide(p+16384)==0x3e4605012ULL && wide(p+20480)==0x3e4610081ULL);
    t.vram.prepared=t.vram.verified=true;
    assert(!vram::check(t,w,true));
    Clock io{};
    for (unsigned i=0;i<3;++i) {
        for (unsigned error:{1u,2u,3u,7u}) {
            auto& q=b.status.header;
            const auto wr=q.write,rd=q.read;
            auto copy=t; Clock fake{}; fake.bad=error;
            auto result=vram::submit(b,fake,copy);
            if (error==7) assert(result==State::answered && copy.vram.status==0x56 && copy.vram.completed==i);
            else assert(result==(error==3 ? State::timeout : State::invalid_message));
            assert(vram::submit(b,fake,copy)==State::invalid_queue);
            b.command.header.write=q.read=rd;
            b.command.header.read=q.write=wr;
        }
        assert(vram::submit(b,io,t)==State::answered && t.vram.completed==i+1);
        assert(vram::submit(b,io,t)==State::invalid_queue);
        if (i==1) w.words[(12288+64)/4]=0x12;
        w.words[32767]^=1;
        assert(!vram::check(t,w,false));
        w.words[32767]^=1;
        assert(vram::check(t,w,false));
        t.vram.verified=true;
    }
    auto baseline=t;
    assert(park(baseline,true) && t.replies==16 && t.consumed==18);
    assert(wide(p+20488)==0x3e45f0081ULL && wide(p+20496)==0x3e45d0081ULL);
    assert(wide(p+20504)==0x3e45c0081ULL);
    for (unsigned i=0;i<16;++i) assert(wide(p+20512+i*8)==t.vram.root-(20-i)*65536+129);
    for (unsigned i=0;i<12;++i) assert(wide(p+16400+i*16)==t.vram.root+24576+i*256+18);
    for (unsigned i=0;i<360;++i) assert(wide(p+24576+i*8)==129+i*65536);
    assert(!wide(p+24576+360*8));
    assert(wide(p+16400+12*16)==t.vram.root+24576+12*256+18);
    for (unsigned i=0;i<16;++i) assert(wide(p+24576+12*256+i*8)==t.vram.root-(36-i)*65536+129);
    assert(!wide(p+24576+12*256+16*8));
    assert(!wide(p+20640));
    w.fifo[16383]=1;
    assert(!vram::check(t,w,false));
    w.fifo[16383]=0;
    auto& c=t.caps;
    c.engines=3; c.engine[0]=9; c.engine[1]=13; c.engine[2]=14;
    assert(!channel::choose(c,15));
    c.classes=4; c.oclass[1]=0xa06c; c.oclass[2]=0xca6f; c.oclass[3]=0xcab5;
    assert(!channel::choose(c,UINT32_MAX) && !channel::choose(c,63));
    t.channel.engine=channel::choose(c,15);
    assert(t.channel.engine==13);
    for (unsigned i=0;i<fifo_steps;++i) {
        if (i==1) {
            assert(t.channel.method_size==0x4000);
            assert(channel::submit(b,io,t,15)==State::invalid_queue);
            t.channel.method_pa=0x24000000;
        }
        for (unsigned error:{1u,2u,3u,7u,13u,14u,15u}) {
            if (error==15 && i!=6) continue;
            if (error==14 && i!=5) continue;
            if (error==13 && i!=2) continue; // Phase 7A CA6F rejection
            auto& q=b.status.header;
            const auto wr=q.write,rd=q.read;
            auto copy=t; Clock mock{}; mock.bad=error;
            auto st=channel::submit(b,mock,copy,15);
            if (error==7) assert(st==State::answered && copy.channel.status==0x56 && park(copy,true)==(i!=disable_step));
            else if (error==13) {
                assert(st==State::failed && copy.status==0x1f && copy.detail==0x1f);
                assert(copy.channel.completed==2 && copy.replies==18 && !park(copy,true));
            }
            else assert(st==(error==3 ? State::timeout : State::invalid_message) && !park(copy,true));
            assert(channel::submit(b,mock,copy,15)==State::invalid_queue);
            b.command.header.write=q.read=rd;
            b.command.header.read=q.write=wr;
        }
        assert(channel::submit(b,io,t,15)==State::answered && t.channel.completed==i+1);
        if (i==2) w.state[0]=1;
        if (i==enable_step) copy_test(t,w);
        assert(vram::check(t,w,false));
    }
    assert(channel::submit(b,io,t,15)==State::invalid_queue);
    assert(park(t,true) && t.replies==25 && t.consumed==27);
}
static void display_reply_test() {
    // Reproduce the 12D.2 envelope with a full, matching allocation
    // payload. A failed RPC must never turn into a successful channel.
    for (unsigned cls:{0xca7du,0xca7eu}) for (unsigned fault=0;fault<=9;++fault) {
        b.status.header={0,0x40000,4096,63,0,1,32,4096,0};
        b.status.header.write=3;
        b.status.header.read=48;
        b.command.header.read=2;
        Trace t{};
        t.requests=46; t.replies=45; t.read=2;
        auto& g=t.graphics;
        g.pending=true;
        g.op=gr::alloc(0xca700000,cls<<16,cls,40);
        auto* p=entry(b.status,2);
        memset(p,0,page);
        message(2,rm_alloc,104);
        put(p+64,0xffff); put(p+68,0xffff); put(p+72,45);
        auto* a=p+80;
        put(a,client_id); put(a+4,g.op.parent); put(a+8,g.op.object);
        put(a+12,cls); put(a+20,40);
        if (fault==1) put(p+72,44);
        if (fault==2) put(a+4,device_id);
        if (fault==3) put(a+8,g.op.object+1);
        if (fault==4) put(a+12,0xca70);
        if (fault==5) put(p+56,64);
        if (fault==6) put(p+68,0x1f);
        if (fault==7) put(a+20,39);
        if (fault==8) put(p+64,0x1f);
        if (fault==9) put(a+16,0x22);
        Clock timer{};
        const auto state=poll(b,timer,t);
        if (!fault || fault==9) {
            assert(state==State::answered && !g.pending && g.status==(fault?0x22u:0xffffu));
            assert(t.read==3 && t.replies==46 && b.command.header.read==3 && g.replies==1);
        } else {
            assert(state!=State::answered && g.pending && t.read==2 && t.replies==45);
            assert(b.command.header.read==2 && !g.replies);
        }
        memset(p,0,page);
    }
    b.command.header={}; b.status.header={};
    puts("12E.2 CA7D/CA7E failure retirement, inner status and corrupt replies passed");
}
static void display_error_test() {
    struct Sink : Clock {
        unsigned length=0,lines=0;
        char text[257]{};
        void checkpoint(const char* line) {
            const char prefix[]="16A.1 firmware text | ";
            assert(strlen(line)<=120 && !strncmp(line,prefix,sizeof(prefix)-1));
            for(const char* p=line+sizeof(prefix)-1;*p;++p) {
                assert(*p>=32 && *p<127 && length<256);
                text[length++]=*p;
            }
            ++lines;
        }
    };
    for (unsigned fault=0;fault<8;++fault) {
        b.status.header={0,0x40000,4096,63,0,1,32,4096,0};
        b.status.header.read=52;
        b.status.header.write=0;
        b.command.header.read=62;
        auto* p=entry(b.status,62);
        memset(p,0,page);
        message(62,0x1006,header+error_log_bytes);
        put(p+80,56); put(p+84,3); put(p+88,9);
        memset(p+92,'A',256); p[95]=10; p[347]='Z';
        Trace t{};
        t.read=62; t.state=State::ready; t.client=Client::allocated;
        t.requests=t.replies=50;
        t.graphics.scheduled=t.graphics.copy_scheduled=true;
        if (fault==1) put(p+80,79);
        if (fault==2) put(p+56,header+4);
        if (fault==3) t.graphics.pending=true;
        if (fault==4) put(p+64,1);
        if (fault==5) put(p+60,0x1005);
        if (fault==6) put(p+60,0x1004);
        Sink sink{};
        const auto result=poll(b,sink,t,true,fault!=7);
        if (!fault) {
            assert(result==State::display_fault && t.display_faults==1 && t.read==0 &&
                   b.command.header.read==0 && t.replies==50);
            assert(sink.lines==3 && sink.length==256 && sink.text[3]==' ' && sink.text[255]=='Z');
            assert(poll(b,sink,t,true)==State::drained);
        } else {
            assert(result==State::failed && !t.display_faults && t.read==62 && b.command.header.read==62);
        }
        memset(p,0,page);
    }
    b.command.header={}; b.status.header={};
    puts("16A.1 Xid text, ring wrap, malformed log, unknown fault and pending RPC guards passed");
}
int main() {
    display_reply_test();
    display_error_test();
    Device d{0xd8000000,0xf800000000,0xfc00000000,0x100,0x2c0210de,0x123410de,0xa1,0x167ffff};
    assert(!stage(b,d));
    b.command.header={0,0x40000,4096,63,0,1,32,4096,0};
    b.status.header=b.command.header;
    assert(stage(b,d) && b.command.header.write==2 && !stage(b,d));
    for (unsigned i=0;i<2;++i) {
        auto* p=entry(b.command,i);
        uint32_t sum=0;
        for (unsigned j=0;j<4096;j+=4) sum^=load(p+j);
        assert(!sum && load(p+36)==i && load(p+40)==1);
        assert(load(p+60)==72+i && load(p+72)==0 && load(p+64)==UINT32_MAX);
    }
    auto* sys=entry(b.command,0)+80;
    assert(wide(sys+64)==0x1680000);
    assert(load(sys-24)==960 && load(sys)==d.bar0 && load(sys+12)==0xf8);
    assert(load(sys+20)==0xfc && load(sys+32)==0x100 && load(sys+80)==0x92000);
    assert(load(sys+92)==d.subsystem && sys[896]==1);
    auto* reg=entry(b.command,1)+80;
    assert(load(reg-24)==32+load(reg) && load(reg+4)==2 && load(reg+16)==0 && load(reg+32)==1);
    assert(!std::strcmp((char*)reg+load(reg+8),"RMSecBusResetEnable"));
    assert(!std::strcmp((char*)reg+load(reg+24),"RMForcePcieConfigSave"));
    auto& q=b.status.header;
    auto check=[&](State state,unsigned posted,unsigned consumed=2,bool delayed=false) {
        q.write=posted;
        q.read=consumed;
        b.command.header.read=0;
        Trace trace{};
        Clock timer{};
        timer.delayed=delayed;
        assert(poll(b,timer,trace)==state);
        assert(timer.waits<=2000);
        if (state==State::timeout) assert(timer.waits==2000);
        return trace;
    };
    message(0,init_done);
    Trace stopped{};
    Clock slow{};
    slow.limit=7;
    assert(poll(b,slow,stopped)==State::timeout && slow.waits==7);
    check(State::timeout,0);
    check(State::ready,0,2,true);
    check(State::invalid_queue,63);
    check(State::invalid_queue,1,1);
    check(State::invalid_queue,1,3);
    q.entry_offset=8;
    check(State::invalid_queue,1);
    q.entry_offset=4096;
    auto* p=entry(b.status,0);
    put(p+64,5);
    check(State::failed,1);
    message(0,0x1002);
    check(State::unsupported,1);
    message(0,0x1006,36);
    put(p+80,79);
    assert(check(State::failed,1).detail==79);
    message(0,init_done,31);
    check(State::invalid_message,1);
    message(0,init_done,65536);
    check(State::invalid_message,1);
    message(0,0x100c,4096);
    check(State::invalid_message,1);
    message(2,init_done);
    assert(check(State::ready,3).events==2 && b.command.header.read==3);
    put(p+52,0);
    check(State::invalid_message,3);
    for (unsigned bad=0;bad<=4;++bad) {
        q.write=62; q.read=2;
        b.command.header.write=2; b.command.header.read=62;
        Trace t{};
        t.state=State::ready; t.read=62; t.consumed=2;
        Clock timer{};
        timer.bad=bad;
        if (bad) {
            assert(query(b,timer,t)==(bad==3 ? State::timeout : State::invalid_message));
            assert(!t.replies && query(b,timer,t)==State::invalid_queue);
        } else {
            for (unsigned i=1;i<=3;++i) {
                assert(query(b,timer,t)==State::answered && t.replies==i);
                assert(t.info.bytes==0x400000000ULL && t.info.width==256 &&
                       t.info.regions==2 && t.info.bar1==0xabcde000u);
                auto& region=t.info.region[1];
                assert(region.base==0x1680000 && region.limit==0x3eaffffffULL &&
                       region.reserved==0x10000 && region.protected_memory==1);
            }
            assert(query(b,timer,t)==State::invalid_queue);
        }
    }
    for (unsigned level=0;level<3;++level)
    for (unsigned bad:{0u,3u,5u,6u,7u,8u,9u,10u,11u,12u}) {
        q.write=62; q.read=5;
        b.command.header.write=5; b.command.header.read=62;
        Trace t{};
        t.state=State::ready; t.read=62; t.consumed=5; t.requests=t.replies=3;
        Clock timer{};
        for (unsigned i=0;i<level;++i) {
            assert(allocate_next(b,timer,t)==State::answered);
            assert(allocate_next(b,timer,t)==State::invalid_queue);
            assert(query(b,timer,t)==State::answered);
        }
        timer.bad=bad;
        State result=allocate_next(b,timer,t);
        assert(allocate_next(b,timer,t)==State::invalid_queue);
        if (bad) {
            assert(result==(bad==3 ? State::timeout : bad==9 ? State::failed : State::invalid_message));
            assert(t.client==Client::failed && !t.handles[level] && !park(t,true));
            assert(query(b,timer,t)==State::invalid_queue);
        } else {
            assert(result==State::answered && t.client==Client::allocated && t.handles[level]==hierarchy[level].handle);
            auto stale=t;
            stale.handles[level]=0;
            assert(query(b,timer,stale)==State::invalid_queue);
            assert(query(b,timer,t)==State::answered && t.replies==5+2*level);
            if (level<2) { assert(!park(t,true)); continue; }
            auto ready=t;
            assert(!park(ready,true));
            for (unsigned i=0;i<4;++i) {
                for (unsigned error=1;error<=10;++error) {
                    if ((error==8 && !i) || (error==9 && i!=2)) continue;
                    const auto w=q.write,r=q.read;
                    auto copy=t;
                    Clock mock{};
                    mock.bad=error;
                    auto result=discover(b,mock,copy);
                    if (error==7) {
                        assert(result==State::answered && copy.caps.status==0x56 &&
                               copy.caps.valid==t.caps.valid && copy.caps.done==i+1);
                    } else {
                        assert(result==(error==3 ? State::timeout : State::invalid_message));
                        assert(discover(b,mock,copy)==State::invalid_queue);
                    }
                    b.command.header.write=q.read=r;
                    b.command.header.read=q.write=w;
                }
                assert(discover(b,timer,t)==State::answered);
            }
            assert(t.caps.valid==15 && t.caps.arch==0x30 && t.caps.subrevision==2 &&
                   t.caps.engines==2 && t.caps.engine[1]==9 && t.caps.memory[2]==256 &&
                   t.caps.classes==1 && t.caps.oclass[0]==0x1234);
            assert(discover(b,timer,t)==State::invalid_queue);
            memory_test(t);
            auto failed=t;
            assert(!park(failed,false) && failed.client==Client::failed);
            assert(park(t,true) && t.client==Client::parked && t.consumed==15 && t.replies==13);
            assert(query(b,timer,t)==State::invalid_queue);
        }
    }
    std::puts("Phase 9A+9B hierarchy, VASPACE, CE selection, FIFO, bind, readback and PCI gates passed");
}
