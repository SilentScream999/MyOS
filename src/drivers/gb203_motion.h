#pragma once
#include "gb203_gr_run.h"
#include "gb203_frame.h"

namespace nvidia::gr {
constexpr unsigned ce_group=0xa06c0003,ce_channel=0xf1f00003;
constexpr unsigned ce_fifo=3*span,ce_put=(4096+3*512+0x8c)/4;
constexpr unsigned ce_marker=0x509dface,ce_test=0x9800;
constexpr unsigned frame_src=vram::screen+4*vram::margin;
static_assert(ce_test>channel::marker && ce_test+4096<=motion_release-4);
static_assert(frame_src+vram::pixels*4<vram::scanout);
static_assert(ce_release+4*channel::entries<span);

static bool ce_route(const uint8_t* p) {
    if (load(p) || !load(p+4) || load(p+4)>32 || p[8]>1) return false;
    bool found=false;
    for (unsigned i=0;i<load(p+4);++i) {
        auto* e=p+12+i*100;
        if (load(e+12)!=13 || load(e+44)!=0xd03400) continue;
        if (load(e+56)!=0xc1a000 || load(e+16)!=0x45 || !load(e+80) ||
            load(e+80)>2 || load(e+64)!=9) return false;
        found=true;
    }
    return found;
}

static channel::Packet blit(unsigned j) {
    using channel::method;
    channel::Packet p{};
    if (!j) {
        p.emit(method(0x5c,5)); p.emit(ce_release); p.emit(vram::va>>32);
        p.emit(ce_marker); p.emit(0); p.emit(1);
        return p;
    }
    if (j==1) { p.emit(method(0,1)); p.emit(0xcab5); }
    p.emit(method(0x240,3)); p.address(ce_release+4*(j%channel::entries)); p.emit(ce_marker+j);
    p.emit(method(0x400,4)); p.address(frame_src);
    p.address(j==1 ? ce_test : vram::scanout);
    if (j==1) { p.emit(method(0x418,1)); p.emit(4096); }
    else {
        p.emit(method(0x410,4)); p.emit(4*frame_width); p.emit(vram::display_pitch);
        p.emit(4*frame_width); p.emit(frame_height);
    }
    p.emit(method(0x300,1)); p.emit(j==1 ? 0x18e : 0x38e);
    return p;
}

// Match the entire measured mode throughout this one-boot session.
// Poll both coordinates in latch order. Never change a mode or interrupt.
template<class Bar>
static bool mode(Bar& bar) {
    return armed.matches([&](unsigned reg){return bar(reg);});
}
template<class Bar>
static unsigned line(Bar& bar) {
    const unsigned y=bar(0x616330)&65535,x=bar(0x616334)&65535;
    return x<(armed.total&65535) && y<armed.lines() ? y : UINT32_MAX;
}
template<class Bar,class IO>
static bool blank(Bar& bar,IO& io,unsigned& launch_line,bool active=false) {
    if (!mode(bar)) return false;
    const auto start=io.cycles();
    for (unsigned i=0;i<250000 && io.cycles()-start<io.cycles_per_ms()*3*armed.period/1000 && !io.expired();++i) {
        const auto y=line(bar);
        if (y==UINT32_MAX) return false;
        if (y>=armed.blank_end() && y<armed.blank_start()) active=true;
        else if (active && (y>=armed.blank_start() || y<6)) { launch_line=y; return true; }
    }
    return false;
}

// Only for the verified 1500-line, 200 Hz mode. Coordinates in the
// descriptor are visible rows. The hardware line counter includes blank.
struct ScanBand {
    unsigned top=0,rows=0;
    static constexpr unsigned total=1500,origin=51,guard_lines=24,reserve=420;
    bool valid() const { return rows && rows<=720 && top<=1440-rows; }
    unsigned age(unsigned y) const {
        return (y+total-origin-top-rows)%total;
    }
    // Wait until the complete band is behind the beam. Leave at least
    // 420 lines (~1.4 ms) before the first row is scanned again.
    unsigned wait(unsigned y) const {
        const unsigned passed=age(y);
        if (passed<guard_lines) return guard_lines-passed;
        return passed<=total-rows-reserve ? 0 : total-passed+guard_lines;
    }
    bool retired(unsigned start,unsigned end,unsigned us) const {
        if (!valid() || start>=total || end>=total || wait(start)) return false;
        const unsigned a=age(start),b=age(end),limit=total-rows;
        return b>=a && b+guard_lines<limit &&
               uint64_t(us)*300 < uint64_t(limit-a-guard_lines)*4950/5;
    }
};
// CPU-only comparison cache, never the DMA destination. The frozen
// snapshot remains read-only to both readers until presentation retires.
struct HostMirror {
    const uint32_t* src=nullptr;
    uint32_t* dest=nullptr;
    unsigned width=0,rows=0;
    void update() const {
        for (unsigned y=0;y<rows;++y)
            __builtin_memcpy(dest+y*frame_stride,src+y*frame_stride,width*4);
    }
};
// Compare only ordinary aligned VRAM through the PRAMIN data aperture.
// Never widen register, queue pointer, guard or completion reads. Probe on
// an unpublished packet against the scalar path before enabling paired reads.
struct CommandReadback {
    bool enabled=false,qualified=false;
    unsigned fallback=0;
    uint64_t pairs=0,words=0;
    static bool scalar(const volatile uint32_t* p,const uint32_t* expected,unsigned n) {
        for(unsigned i=0;i<n;++i) if (p[i]!=expected[i]) return false;
        return true;
    }
    static bool paired(const volatile uint32_t* p,const uint32_t* expected,unsigned n) {
        typedef uint64_t Pair __attribute__((may_alias));
        for (unsigned i=0;i+1<n;i+=2) {
            const auto value=*reinterpret_cast<const volatile Pair*>(p+i);
            if (value!=(uint64_t(expected[i])|(uint64_t(expected[i+1])<<32))) return false;
        }
        return !(n&1) || p[n-1]==expected[n-1];
    }
    bool verify(const volatile uint32_t* p,const uint32_t* expected,unsigned n) {
        words+=n;
        if (!enabled || (uintptr_t(p)&7) || n<2) return scalar(p,expected,n);
        if (!qualified) {
            if (!scalar(p,expected,n)) return false;
            if (!paired(p,expected,n)) {
                enabled=false;
                ++fallback;
                return scalar(p,expected,n);
            }
            qualified=true;
            return true;
        }
        if (!paired(p,expected,n)) return false;
        pairs+=n/2;
        return true;
    }
};
struct Motion {
    CommandReadback readback{};
    bool private_preview=false;
    const uint32_t* splash=nullptr;
    template<class Window,class IO>
    bool check_gradient(Window& w,IO& io,uint64_t root,uint32_t* frame,bool final) const {
        if (!splash) return read_frame(w,io,root,frame);
        return private_preview && sample_gradient(w,io,root,final);
    }
    bool dirty=false;
    unsigned count=0,in_blank=0,gr_max=0,ce_max=0;
    unsigned start_y=0,end_y=0,late=0,active_end=0;
    unsigned bands=0,band_misses=0;
    uint64_t band_start=0,rest_us=0,raster_poll_us=0,fence_poll_us=0;
    uint64_t gr_us=0,ce_us=0,all_ce_us=0;
    unsigned last_poll=0,last_us=0;
    uint64_t band_poll_us=0,shader_poll_us=0,extra_us=0;
    unsigned extra_sleeps=0;
    // The CE queue wraps only after each previous fence has retired.
    // FIFO, packet and signal slots wrap independently of the signal value.
    // PRAMIN page pointers alias one global window.
    template<class Window,class IO,class Bar,class Safe,class Prepare=decltype(nullptr)>
    bool submit(Window& w,IO& io,Bar& bar,Safe safe,uint64_t root,unsigned bell,
                bool copy,unsigned j,const channel::Packet& packet,bool upload=false,ScanBand band={},unsigned nap_us=0,
                HostMirror mirror={},Prepare prepare=nullptr) {
        if (mirror.src && (!copy || !upload || !mirror.dest || mirror.dest==mirror.src ||
            !mirror.width || mirror.width>frame_width || !mirror.rows || mirror.rows>frame_height)) return false;
        const bool visible=copy && j>=2 && !upload;
        if (visible && !armed.bands()) return false;
        if (!packet.count || packet.count>32 || j>=channel::limit || (!copy && j<3) || !safe()) return false;
        const bool rainbow=!copy && j>=vram::frames+3;
        const unsigned seq=j-3-vram::frames;
        const unsigned desc=(j-3)%vram::frames;
        const unsigned index=j%channel::entries;
        const auto offset=copy ? ce_fifo : unsigned(span);
        const auto addr=vram::va+offset+4096+(j%channel::packets)*128;
        auto* fifo=w.page(root-(copy ? 5 : 1)*span);
        if (!fifo) return false;
        auto* entry=fifo+2*index;
        if (j<channel::entries) {
            if (entry[0] || entry[1]) return false;
        } else {
            const unsigned prior=j-channel::entries;
            const auto old=vram::va+offset+4096+(prior%channel::packets)*128;
            const auto old_count=copy ? blit(prior).count : prior ? dispatch(true).count : channel::encode(0,0).count;
            if (entry[0]!=uint32_t(old) || entry[1]!=((old_count<<10)|uint32_t(old>>32)))
                return false;
        }
        auto* pb=fifo+1024+(j%channel::packets)*32;
        for (unsigned k=0;k<packet.count;++k) pb[k]=packet.data[k];
        const unsigned high=(packet.count<<10)|uint32_t(addr>>32);
        entry[0]=uint32_t(addr); entry[1]=high;
        __asm__ volatile("mfence" ::: "memory");
        if (entry[0]!=uint32_t(addr) || entry[1]!=high) return false;
        if (!readback.verify(pb,packet.data,packet.count)) return false;
        const unsigned slot=copy ? ce_release/4+index : motion_release/4+4*desc;
        auto* data=w.page(root+span);
        const uint64_t old_signal=rainbow ? (seq<vram::frames ? motion_signal(desc) : rainbow_signal(seq-vram::frames)) :
            copy && j>=channel::entries ? ce_marker+j-channel::entries : 0u;
        if (!data || data[slot]!=uint32_t(old_signal) || (!copy && (data[slot+1]!=uint32_t(old_signal>>32) ||
            data[slot-1]!=guard || data[slot+2]!=guard)))
            return false;
        auto* user=w.page(root-2*span);
        const unsigned put=copy ? ce_put : userd_put;
        if (!user || user[put]!=index || !safe()) return false;
        const auto rate=io.cycles_per_ms();
        if (rate<1000 || rate>100000000) return false;
        uint64_t start=0;
        auto publish=[&]() {
            if (visible) {
                if (band.rows) {
                    if (!band.valid() || !mode(bar)) return false;
                    // Final check after queue setup, immediately before GPPut.
                    // A deschedule may have consumed the original opening.
                    const auto began=io.cycles();
                    bool ready=false;
                    for (unsigned k=0;k<100000 && io.cycles()-began<rate*10 && !io.expired();++k) {
                        start_y=line(bar);
                        if (start_y==UINT32_MAX) return false;
                        if (!band.wait(start_y)) { ready=true; break; }
                        __asm__ volatile("pause");
                    }
                    raster_poll_us+=(io.cycles()-began)/(rate/1000);
                    if (!ready) return false;
                } else if (!blank(bar,io,start_y)) return false;
                dirty=true;
            }
            start=io.cycles();
            if (visible && band.rows) band_start=start;
            const unsigned next=(index+1)%channel::entries;
            user[put]=next;
            __asm__ volatile("mfence" ::: "memory");
            if (user[put]!=next) return false;
            io.doorbell(bell);
            return true;
        };
        // Only sleep after signaling. For large bands, keep the raster
        // check and GPPut together off the kernel gate. Reacquire the
        // gate before the timer, reselect PRAMIN afterwards and verify
        // retirement against the original launch line and timestamp.
        bool published=false,can_rest=false;
        // Fill separate retired descriptor slots while this grid runs.
        // No further commands are published here. Even if preparation
        // fails the caller must observe this grid's guarded completion.
        if constexpr (requires { prepare(); }) {
            if (!rainbow || mirror.src || !publish()) return false;
            published=true;
            prepare();
            const auto elapsed=(io.cycles()-start)/(rate/1000);
            nap_us=elapsed+20<nap_us ? nap_us-unsigned(elapsed) : 0;
            can_rest=true;
        }
        if (mirror.src) {
            if (!publish()) return false;
            published=true;
            // The live session aborts on any later error. Recovery repaints
            // every block, so a failed fence cannot leave a trusted mirror.
            if constexpr (requires { typename Bar::WaitScope; }) {
                typename Bar::WaitScope scope;
                mirror.update();
            } else mirror.update();
            const auto elapsed=(io.cycles()-start)/(rate/1000);
            nap_us=elapsed<nap_us ? nap_us-unsigned(elapsed) : 0;
            if (nap_us<20) nap_us=0;
        }
        if constexpr (requires {bar.rest(1u);}) {
            if (!published && nap_us && (rainbow || upload || (visible && band.rows))) {
                if constexpr (requires { typename Bar::WaitScope; }) {
                    if (visible) {
                        typename Bar::WaitScope scope;
                        if (!publish()) return false;
                    } else if (!publish()) return false;
                } else if (!publish()) return false;
                published=true;
            }
            if (published && nap_us && bar.rest(nap_us)) {
                rest_us+=nap_us;
                can_rest=rainbow || upload;
            }
        }
        // Unexpectedly long grids and DMA can outlast the prediction.
        // Keep one deadline and one doorbell across bounded timer waits.
        // The scanout path always checks retirement immediately after its
        // initial wait. Never sleep with the gate released or reuse a mapping.
        uint64_t active_cycles=0;
        unsigned checks=0,rounds=0;
        const uint64_t target=copy ? ce_marker+j : rainbow ? rainbow_signal(seq) : motion_signal(desc);
        const char* failure="15A queue publish failed";
        uint32_t observed_lo=0,observed_hi=0;
        bool sampled=false;
        bool pause_requested=false;
        auto transfer=[&]() {
            if (!published) {
                if (!publish()) return false;
                published=true;
            }
            const auto polling=io.cycles();
            data=w.page(root+span);
            if (!data) { failure="15A fence page selection failed"; return false; }
            while (checks<500000 && !io.expired() && io.cycles()-start<rate*200) {
                ++checks;
                if (data[slot]!=uint32_t(target) || (!copy && data[slot+1]!=uint32_t(target>>32))) {
                    if (can_rest && rounds<10 && !(checks&15)) {
                        const auto elapsed=io.cycles()-polling;
                        if (elapsed>=(rounds?16:45)*(rate/1000)) {
                            active_cycles+=elapsed;
                            pause_requested=true;
                            return false;
                        }
                    }
                    __asm__ volatile("pause");
                    continue;
                }
                const auto done=io.cycles();
                last_poll=(active_cycles+done-polling)/(rate/1000);
                fence_poll_us+=last_poll;
                if (visible && band.rows) band_poll_us+=last_poll;
                if (rainbow) shader_poll_us+=last_poll;
                const unsigned us=(done-start)/(rate/1000);
                last_us=us;
                // Include host uploads and private scanout copies in GPU
                // monitoring. The older band timing metric stays separate.
                if (copy) all_ce_us+=us;
                if (visible) {
                    const auto y=line(bar);
                    if (y==UINT32_MAX) { failure="15A invalid scan line after copy"; return false; }
                    end_y=y;
                    if (band.rows) {
                        ++bands;
                        if (!band.retired(start_y,y,us)) ++band_misses;
                    }
                    if (us>=200) ++late;
                    if (y>=51 && y<1491) ++active_end;
                    if ((y<51 || y>=1491) && us<200) ++in_blank;
                    ce_us+=us;
                    if (us>ce_max) ce_max=us;
                } else if (!copy) {
                    if (data[slot-1]!=guard || data[slot+2]!=guard) {
                        failure="15A completion guard mismatch";
                        return false;
                    }
                    gr_us+=us;
                    if (us>gr_max) gr_max=us;
                }
                return true;
            }
            // Snapshot only on failure while the completion page is still
            // selected. Logging must wait until the upload scope has ended.
            failure=checks>=500000 ? "15A fence poll limit" :
                    io.expired() ? "15A session deadline during fence" : "15A fence timeout";
            observed_lo=data[slot];
            if (!copy) observed_hi=data[slot+1];
            sampled=true;
            return false;
        };
        // The desktop reader uses permanently mapped, read-only head
        // registers. No logging or page-table changes while off the gate.
        for (;;) {
            pause_requested=false;
            bool ok;
            if constexpr (requires { typename Bar::WaitScope; }) {
                typename Bar::WaitScope scope;
                ok=transfer();
            } else ok=transfer();
            if (ok) return true;
            if (!pause_requested) break;
            if constexpr (requires {bar.rest(1u);}) {
                const unsigned delay=rainbow ? (rounds>=3?120:60) : (nap_us>=850?250:65);
                ++rounds;
                if (bar.rest(delay)) {
                    rest_us+=delay;
                    ++extra_sleeps;
                    extra_us+=delay;
                } else can_rest=false;
            } else break;
        }
        io.checkpoint(failure);
        io.progress("15A doorbell sent:",published);
        io.progress("15A fence polls:",checks);
        if (published) io.progress("15A fence elapsed us:",(io.cycles()-start)/(rate/1000));
        if (sampled) {
            io.progress("15A fence expected low:",uint32_t(target));
            io.progress("15A fence observed low:",observed_lo);
            if (!copy) {
                io.progress("15A fence expected high:",uint32_t(target>>32));
                io.progress("15A fence observed high:",observed_hi);
            }
        }
        io.progress(copy ? "CE raster, submit or fence failure at:" : "GR submit or fence failure at:",j);
        return false;
    }

    template<class Window,class IO,class Bar,class Safe>
    bool play(Window& w,IO& io,Bar& bar,Safe safe,uint64_t root,unsigned gr_bell,
              uint32_t* backup) {
        constexpr unsigned ce_bell=0x400d0003;
        if (!mode(bar) || !submit(w,io,bar,safe,root,ce_bell,true,0,blit(0))) return false;
        io.checkpoint("9D CE parser marker verified");
        if (!submit(w,io,bar,safe,root,ce_bell,true,1,blit(1))) return false;
        auto* test=w.page(root+span);
        if (!test) return false;
        for (unsigned i=0;i<1024;++i) if (test[ce_test/4+i]!=pixel(i)) return false;
        io.checkpoint("9D CE private copy matched 1024 pixels");
        const bool captured=splash ? private_preview && copy_splash(w,io,splash,backup)
                                   : capture(w,io,backup);
        if (!captured || !safe()) return false;
        const auto start=io.cycles(),rate=io.cycles_per_ms();
        for (unsigned i=0;i<vram::frames;++i) {
            if (io.cycles()-start>rate*5000) return false;
            if (!submit(w,io,bar,safe,root,gr_bell,false,i+3,dispatch(true,i))) return false;
            const unsigned x=197*i%frame_width,y=113*i%frame_height;
            const unsigned index=y*frame_width+x;
            const unsigned off=vram::margin*4+4*index;
            auto* src=w.page(vram::frame_base(root)+(off/span)*span);
            if (!src || src[(off%span)/4]!=pixel(index,i+1)) {
                io.progress("9D wrong shader sample frame:",i); return false;
            }
            auto cmd=blit(i+2);
            if (private_preview) {
                if (cmd.count!=16 || cmd.data[8]!=vram::scanout || cmd.data[11]!=vram::display_pitch) return false;
                cmd.data[8]=vram::back;
            }
            if (!submit(w,io,bar,safe,root,ce_bell,true,i+2,cmd,private_preview)) return false;
            auto* dst=w.page((private_preview ? vram::back_base(root) : 0)+(y/4)*span);
            if (!dst || dst[(y%4)*frame_stride+x]!=pixel(index,i+1)) {
                io.progress("9D wrong CE sample frame:",i); return false;
            }
            ++count;
            if (!(count%64)) io.progress("9D verified frames:",count);
        }
        io.progress("9D animation elapsed us:",(io.cycles()-start)/(rate/1000));
        io.progress("9D mean GR submit to fence us:",gr_us/count);
        io.progress("9D peak GR submit to fence us:",gr_max);
        io.progress("9D mean CE submit to fence us:",ce_us/count);
        io.progress("9D peak CE submit to fence us:",ce_max);
        io.progress("9D CE fences observed within blank:",in_blank);
        return safe();
    }

    template<class Window,class IO,class Bar,class Safe,class Call,class Live>
    bool start(Window& w,IO& io,Bar& bar,Safe safe,Trace& t,unsigned bell,
               channel::ChannelSamples& gr,Call call,uint64_t method,
               uint32_t* frame,uint32_t* saved,Live live) {
        auto& g=t.graphics;
        const auto root=t.vram.root;
        const auto empty=[](uint8_t*){};
        const auto mask=io.read(0x1040d8);
        if (!safe() || !g.scheduled || !t.vram.verified || !vram::eligible(t) ||
            root!=t.info.region[1].limit+1-3*span || !method || method==t.channel.method_pa ||
            !frame || !saved || frame==saved || !mode(bar) || channel::choose(t.caps,mask)!=13 ||
            !check_gradient(w,io,root,frame,false)) return false;
        io.checkpoint("9D original gradient verified, preparing CE4");
        if (!call(fifo_ops[0],empty)) return false;
        Channel ce{};
        ce.method_pa=method;
        ce.method_size=load(g.response);
        if (!channel::method_valid(ce) || !safe()) return false;
        if (!call(alloc(device_id,ce_group,0xa06c,20),[](uint8_t* p){put(p+8,va_handle);put(p+12,13);}) ||
            !call(alloc(ce_group,ce_channel,0xca6f,368),[&](uint8_t* p){
                put(p+8,vram::va+ce_fifo,8); put(p+16,512);
                put(p+20,(1u<<21)|(3u<<8)|(1u<<7)|(1u<<6));
                put(p+128,13);
                channel::memory(p+144,vram::ce_inst(root),4096);
                channel::memory(p+168,root-2*span+4096+3*512,512);
                channel::memory(p+192,vram::ce_inst(root),512);
                channel::memory(p+216,method,ce.method_size,true);
                put(p+244,0x14);
            }) || !call(ctrl(ce_channel,0xa06f0104,4),[](uint8_t* p){put(p,13);}) ||
            !call(ctrl(ce_channel,0xc36f0108,4),empty)) return false;
        const auto token=load(g.response);
        io.progress("9D CE token:",token);
        if ((token!=3 && token!=0x000d0003 && token!=0x400d0003) ||
            !call(fifo_ops[5],[](uint8_t* p){put(p,13);put(p+336,UINT32_MAX);put(p+672,UINT32_MAX);}) ||
            load(g.response)!=13 || load(g.response+336)!=0xd03400 || load(g.response+672)!=13 ||
            !call(fifo_ops[6],empty) || !ce_route(g.response)) return false;
        channel::ChannelSamples samples{};
        samples.offset=0xc1a00c;
        samples.read(bar,io,"9D CE before scheduling:");
        const auto schedule=ctrl(ce_channel,0xa06f0103,2);
        if (!samples.disabled() || !safe() || io.read(0x1040d8)!=mask ||
            !call(schedule,[](uint8_t* p){p[0]=1;})) return false;
        g.copy_scheduled=true;
        auto ready=[&] {
            if (!safe() || io.read(0x1040d8)!=mask) return false;
            gr.read(bar,io,nullptr);
            samples.read(bar,io,nullptr);
            return gr.active() && samples.active();
        };
        bool ok=samples.confirm(bar,io,true) && play(w,io,bar,ready,root,bell,saved);
        io.progress(private_preview ? "15A private startup frames:" : "9D sampled scanout frames:",count);
        if (ok) ok=live(ready);
        io.checkpoint("9D disabling CE4");
        if (!call(schedule,empty)) return false;
        g.copy_scheduled=!samples.confirm(bar,io,false);
        io.progress("9D CE disable confirmed:",!g.copy_scheduled);
        return ok && !g.copy_scheduled && !(samples.seen&0x1030);
    }
};
}
