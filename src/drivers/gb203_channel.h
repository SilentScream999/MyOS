#pragma once
#include "gb203_vram.h"

namespace nvidia::channel {
constexpr unsigned entries=512,method_limit=1024*1024;
static_assert(entries*8==vram::push_va-vram::fifo_va);

// GB203 advertises COPY0..9 as NV2080 engine types 9..18. Exclude
// graphics-associated engines via GB202 NV_CE_GRCE_MASK before allocation.
static unsigned choose(const rm::Capabilities& c,unsigned mask) {
    if (mask==UINT32_MAX || c.engines>84 || c.classes>100 || c.valid!=15) return 0;
    constexpr unsigned required[]={0xa06c,0xca6f,0xcab5};
    for (unsigned cls : required) {
        bool found=false;
        for (unsigned i=0;i<c.classes;++i) found|=c.oclass[i]==cls;
        if (!found) return 0;
    }
    for (unsigned i=0;i<c.engines;++i) {
        const unsigned e=c.engine[i];
        if (e>=9 && e<=18 && !(mask&(1u<<(e-9)))) return e;
    }
    return 0;
}
static bool method_valid(const rm::Channel& c) {
    return c.method_size && c.method_size<=method_limit && c.method_pa &&
           !(c.method_pa&4095) && c.method_pa<=(1ULL<<47)-c.method_size;
}
static void memory(uint8_t* dest,uint64_t base,unsigned bytes,bool host=false) {
    rm::put(dest,base,8);
    rm::put(dest+8,bytes,8);
    rm::put(dest+16,host ? 1 : 2);
    rm::put(dest+20,host ? 0 : 1);
}
// R570 NV_CHANNEL_ALLOC_PARAMS, 368 bytes. Initially unscheduled.
// Keep channel 0 reserved, use USERD slot 1 on page 0. No physical-mode CE.
constexpr unsigned chid=1,userd_offset=4096+512*chid;
static void arguments(uint8_t* v,const rm::Trace& t) {
    using namespace rm;
    const auto& c=t.channel;
    const auto inst=t.vram.root-2*vram::span;
    put(v+8,vram::fifo_va,8);
    put(v+16,entries);
    put(v+20,(1u<<21)|(1u<<8)|(1u<<7)|(1u<<6));
    // A06C owns hVASpace. Keep the zeroed hContextShare (24) and
    // hVASpace (28) for a grouped CA6F using RM's legacy context share.
    put(v+128,c.engine);
    memory(v+144,inst,4096);
    memory(v+168,inst+userd_offset,512);
    memory(v+192,inst,512);
    memory(v+216,c.method_pa,c.method_size,true);
    put(v+244,0x14); // user privilege, no error or ECC notifier
}
static bool valid_token(unsigned token) {
    // This allocation reserves channel 0 and uses USERD slot 1.
    return (token&0xfff)==chid && !(token&~0x407f0fffu);
}
// GB202 dev_vm.h and Nouveau gb202_chan_doorbell_handle. Firmware
// may supply only the channel vector. Never guess the CE runlist.
static unsigned doorbell_word(const rm::Channel& c) {
    const unsigned supplied=(c.token>>16)&127;
    if (!valid_token(c.token) || c.runlist>=127 || !c.pri_base ||
        c.pri_base>=0xfffffffb || ((supplied || (c.token&(1u<<30))) && supplied!=c.runlist))
        return 0;
    return (1u<<30)|(c.runlist<<16)|(c.token&0xfff);
}
template<class IO>
static rm::State submit(fw::BootBlock& b,IO& io,rm::Trace& t,unsigned mask) {
    using namespace rm;
    auto& c=t.channel;
    const auto& m=t.vram;
    const unsigned index=2+t.requests;
    if (t.state!=State::ready || t.client!=Client::allocated || t.depth!=levels ||
        t.alloc_status || t.caps.done!=control_count || !vram::eligible(t) ||
        !m.verified || !m.prepared || m.pending || m.completed!=3 || m.status ||
        m.root!=t.info.region[1].limit+1-3*vram::span ||
        !c.engine || choose(t.caps,mask)!=c.engine || c.pending || c.completed>=fifo_steps ||
        (c.completed && (!method_valid(c) || c.status)) ||
        (c.completed==5 && !valid_token(c.token)) ||
        (c.completed>=6 && c.completed<=enable_step && !doorbell_word(c)) ||
        t.requests!=fifo_base+c.completed || t.requests!=t.replies || t.consumed!=index ||
        b.command.header.write!=index ||
        __atomic_load_n(&b.status.header.read,__ATOMIC_ACQUIRE)!=index) return State::invalid_queue;
    for (unsigned j=0;j<levels;++j)
        if (t.handles[j]!=hierarchy[j].handle) return State::invalid_queue;
    const auto state=poll(b,io,t,true);
    if (state!=State::drained) return state;
    const auto& op=fifo_ops[c.completed];
    const bool alloc=op.fn==rm_alloc;
    auto* p=entry(b.command,index);
    for (unsigned j=0;j<page;++j) p[j]=0;
    auto* a=p+envelope+header;
    put(a,client_id);
    if (alloc) { put(a+4,op.parent); a+=4; }
    put(a+4,op.object); put(a+8,op.code); put(a+16,op.bytes);
    const unsigned h=alloc ? alloc_header : control_header;
    auto* v=p+envelope+header+h;
    if (c.completed==1) { put(v+8,va_handle); put(v+12,c.engine); }
    if (c.completed==2) arguments(v,t);
    if (c.completed==3) put(v,c.engine);
    if (c.completed==5) {
        put(v,c.engine); // other 83 entries are ENGINE_TYPE_NULL
        put(v+84*4,UINT32_MAX);
        put(v+168*4,UINT32_MAX);
    }
    if (c.completed==enable_step) v[0]=1; // bEnable, bSkipSubmit remains false
    seal(p,index,op.fn,h+op.bytes,t.requests);
    if (io.expired()) return State::timeout;
    c.pending=true; c.status=UINT32_MAX;
    ++t.requests;
    __atomic_store_n(&b.command.header.write,index+1,__ATOMIC_RELEASE);
    io.notify();
    return poll(b,io,t);
}

// CAB5 inherits C6B5's pitched virtual copy and one-word semaphore.
// All three offsets are in the private pattern page. No framebuffer addresses.
constexpr unsigned src=4096,dst=16384,bytes=4096,fence=32768,done=0x7b203ace;
constexpr unsigned marker=36864,entered=0x71ca6f01;
constexpr unsigned put_index=(userd_offset+0x8c)/4;
constexpr uint32_t method(unsigned offset,unsigned count) {
    return 0x20000000u|(count<<16)|(offset>>2); // incrementing, subchannel 0
}
// One command per entry, each in a fresh 128-byte slot. All data,
// including row padding and the two signals, stays inside one private page.
constexpr unsigned repeat_count=16,rect_step=2+repeat_count,fill_step=rect_step+2;
constexpr unsigned total=fill_step+2,bulk=24*1024,out=39*1024;
struct Transfer {
    unsigned from,to,width,rows,in_pitch,out_pitch,color;
};
static constexpr Transfer transfer(unsigned step) {
    if (step==1) return {src,dst,bytes,1,0,0,0};
    if (step<2) return {};
    if (step<rect_step) return {1024+256*(step-2),out,bulk,1,0,0,0};
    if (step==rect_step) return {2048,out+64,512,24,768,640,0};
    if (step==rect_step+1) return {8192,out+512,256,16,384,832,0};
    if (step==fill_step) return {0,out+256,4096,1,0,0,0xff2357ac};
    return {0,out+128,320,20,512,768,0xffe83d71};
}
static constexpr bool valid_plan() {
    if (total>=entries || 4096+128*total>vram::span || marker+4>out) return false;
    for (unsigned i=1;i<total;++i) {
        const auto x=transfer(i);
        if (!x.rows || !x.width || ((x.from|x.to|x.width|x.in_pitch|x.out_pitch)&3) ||
            (x.rows>1 && (x.in_pitch<x.width || x.out_pitch<x.width))) return false;
        const uint64_t last=x.rows-1;
        const auto end=x.to+last*x.out_pitch+x.width;
        if (i==1 ? (x.from+x.width>x.to || end>fence) :
            (x.from+last*x.in_pitch+x.width>fence || x.to<out || end>vram::span)) return false;
    }
    return true;
}
static_assert(valid_plan());
struct Packet {
    uint32_t data[32]{};
    unsigned count=0;
    void emit(unsigned word) { data[count++]=word; }
    void address(unsigned off) {
        emit(uint32_t((vram::va+off)>>32));
        emit(uint32_t(vram::va+off));
    }
};
static Packet encode(unsigned step,unsigned signal) {
    Packet p{};
    if (!step) {
        p.emit(method(0x5c,5)); p.emit(uint32_t(vram::va+marker));
        p.emit(uint32_t((vram::va+marker)>>32)); p.emit(entered); p.emit(0); p.emit(1);
        return p;
    }
    const auto x=transfer(step);
    if (step==1) { p.emit(method(0,1)); p.emit(0xcab5); }
    p.emit(method(0x240,3)); p.address(fence); p.emit(signal);
    if (x.color) {
        // R570 UVM memset_4: map CONST_B to one four-byte component.
        p.emit(method(0x704,2)); p.emit(x.color); p.emit(0x30005);
        p.emit(method(0x408,2)); p.address(x.to);
    } else {
        p.emit(method(0x400,4)); p.address(x.from); p.address(x.to);
    }
    if (x.rows>1) {
        p.emit(method(0x410,4)); p.emit(x.in_pitch); p.emit(x.out_pitch);
    } else p.emit(method(0x418,1));
    // Remap counts pixels. A regular copy counts bytes. Pitches always use bytes.
    p.emit(x.color ? x.width/4 : x.width);
    if (x.rows>1) p.emit(x.rows);
    p.emit(method(0x300,1)); p.emit(0x18e|(x.rows>1 ? 0x200 : 0)|(x.color ? 0x400 : 0));
    return p;
}
// One launch worker owns the reference page. Never write expected pixels to VRAM.
static uint32_t reference[vram::span/4];
static bool matches(volatile uint32_t* data,unsigned& bad,unsigned step,unsigned signal) {
    if (!step) {
        for (unsigned i=0;i<vram::span;i+=4) reference[i/4]=vram::word(0,vram::span+i);
        reference[marker/4]=entered;
    } else {
        const auto x=transfer(step);
        for (unsigned y=0;y<x.rows;++y)
            for (unsigned b=0;b<x.width;b+=4)
                reference[(x.to+y*x.out_pitch+b)/4]=x.color ? x.color : reference[(x.from+y*x.in_pitch+b)/4];
        reference[fence/4]=signal;
    }
    for (unsigned i=0;i<vram::span;i+=4)
        if (data[i/4]!=reference[i/4]) { bad=i; return false; }
    return true;
}
// R570 kernel_fifo_gb202.c uses ENGINE_INFO_TYPE_CHRAM_PRI_BASE
// plus NV_CHRAM_CHANNEL(chid). Restrict reads to the 7B.2 CE4 route.
static unsigned channel_register(const rm::Channel& c) {
    if (c.engine!=13 || c.runlist!=13 || c.pri_base!=0xd03400 ||
        c.chram!=0xc1a000 || c.pbdma!=9 || c.mmu_fault_id!=0x45 ||
        doorbell_word(c)!=0x400d0001) return 0;
    return c.chram+4*chid;
}
// GB202 dev_runlist.h defines readable bits 1..12. Keep the raw
// sample in the log even if the BAR returned an error pattern.
struct ChannelSamples {
    unsigned offset=0,seen=0,count=0,last=0;
    bool active() const {
        // Require a current enable bit and no observed PBDMA, engine or acquire fault.
        return offset && count && (last&2) && !(seen&0x1030);
    }
    bool disabled() const { return offset && count && !(last&2); }
    template<class Reader,class IO>
    void read(Reader& bar,IO& io,const char* stage) {
        if (!offset) return;
        const unsigned raw=bar(offset);
        // Keep space in the fixed USB trace for shutdown and display recovery.
        if (stage || (raw&~0x1ffeu)) io.progress(stage ? stage : "CHRAM invalid:",raw);
        if (raw&~0x1ffeu) {
            io.checkpoint("CHRAM unexpected read, stopping register samples");
            offset=0;
            return;
        }
        last=raw;
        ++count;
        seen|=raw;
    }
    template<class Reader,class IO>
    bool confirm(Reader& bar,IO& io,bool enable) {
        // Allow a short transition after the RPC, even if scheduler ticks stand still.
        const uint64_t start=io.cycles(),ms=io.cycles_per_ms();
        for (unsigned i=0;i<5 && offset;++i) {
            read(bar,io,enable ? "CHRAM after channel enable:" : "CHRAM after channel disable:");
            if (enable ? active() : disabled()) return true;
            if (!offset || (enable && (seen&0x1030)) || i==4 || io.expired()) break;
            for (unsigned spin=0;spin<100000 && io.cycles()-start<(i+1)*ms;++spin)
                __asm__ volatile("pause");
        }
        return false;
    }
    template<class IO>
    void report(IO& io) const {
        io.progress("CHRAM valid sample count:",count);
        if (!count) return;
        io.progress("CHRAM observed bits:",seen);
        io.progress("CHRAM enabled seen:",(seen>>1)&1);
        io.progress("CHRAM pending seen:",(seen>>8)&1);
        io.progress("CHRAM on PBDMA seen:",(seen>>6)&1);
        io.progress("CHRAM on engine seen:",(seen>>7)&1);
        io.progress("CHRAM PBDMA fault seen:",(seen>>4)&1);
        io.progress("CHRAM engine fault seen:",(seen>>5)&1);
        io.progress("CHRAM acquire failure seen:",(seen>>12)&1);
    }
};
template<class IO,class Window>
static bool inspect_userd(IO& io,Window& w,uint64_t root,unsigned expected) {
    auto* state=w.page(root-2*vram::span);
    if (!state) return false;
    // CA6F defines GPPut. The adjacent word is GPGet on earlier hardware.
    const unsigned put=state[put_index];
    if (expected<=2 || expected==total || put!=expected%entries) {
        io.progress("USERD raw +0x88:",state[put_index-1]);
        io.progress("USERD GPPut:",put);
    }
    return put==expected%entries;
}
// Only one command is outstanding. A completed, uniquely fenced copy
// retires both the descriptor and its packet before either can be reused.
// Packet storage has 480 slots, separate from the 512-entry FIFO.
constexpr unsigned packets=(vram::span-4096)/128;
constexpr unsigned limit=0x10000000; // keep the live semaphore sequence unique
static_assert(packets>total+2 && entries==512);
struct Pending { uint64_t start; unsigned step,value; };
template<class IO,class Window,class Sample>
static bool complete(rm::Trace& t,IO& io,Window& w,Sample sample,Pending pending) {
    const auto [start,step,value]=pending;
    const auto root=t.vram.root;
    const auto per_ms=io.cycles_per_ms();
    const bool verbose=step<2 || (step>=rect_step && step<total+2);
    if (step!=t.channel.verified_entries || per_ms<1000 || per_ms>100000000) return false;
    auto* data=w.page(root+vram::span);
    if (!data) return false;
    unsigned polls=0;
    const unsigned target=step ? fence : marker;
    while (polls<1000000 && !io.expired() && io.cycles()-start<(step>=total+2 ? 50 : 500)*per_ms) {
        ++polls;
        if (data[target/4]==value) break;
        if (step<total+2 && (polls==64 || polls==4096 || polls==65536)) {
            io.progress("CHRAM poll number:",polls);
            sample(step ? "CHRAM during copy wait:" : "CHRAM during marker wait:");
        }
        __asm__ volatile("pause");
    }
    const auto elapsed=(io.cycles()-start)/(per_ms/1000);
    const auto observed=data[target/4];
    if (step<2 || (step>=rect_step && step<total+2) || observed!=value) {
        io.progress("Elapsed us:",elapsed);
        io.progress(step ? "CE semaphore:" : "CA6F parser marker:",observed);
    }
    if (!sample(!verbose ? nullptr : step ? "CHRAM after copy wait:" : "CHRAM after marker wait:")) return false;
    if (observed!=value) {
        inspect_userd(io,w,root,step+1);
        return false;
    }
    return inspect_userd(io,w,root,step+1);
}
template<class IO,class Window,class Sample>
static bool execute(rm::Trace& t,IO& io,Window& w,Sample sample,unsigned step,
                    const Packet& packet,unsigned value,Pending* pending=nullptr) {
    auto& c=t.channel;
    const auto root=t.vram.root;
    const auto bell=doorbell_word(c);
    const uint64_t per_ms=io.cycles_per_ms();
    if (step!=c.verified_entries || step>=limit || !packet.count || packet.count>32 ||
        !bell || io.expired() || per_ms<1000 || per_ms>100000000 ||
        c.completed!=rm::disable_step || c.pending || c.status) return false;
    const unsigned count=packet.count,offset=(step%packets)*128;
    const unsigned slot=step%entries,put=(step+1)%entries;
    auto* q=w.page(root-vram::span);
    if (!q) return false;
    if (step<entries) {
        if (q[2*slot] || q[2*slot+1]) return false;
    } else {
        const auto old=vram::push_va+((step-entries)%packets)*128;
        const auto high=q[2*slot+1];
        if (q[2*slot]!=uint32_t(old) || (high&1023)!=uint32_t(old>>32) ||
            !(high>>10) || (high>>10)>32) return false;
    }
    auto* pb=q+1024+offset/4;
    for (unsigned i=0;i<count;++i) pb[i]=packet.data[i];
    const auto addr=vram::push_va+offset;
    const unsigned high=uint32_t(addr>>32)|(count<<10);
    q[2*slot]=uint32_t(addr);
    q[2*slot+1]=high;
    __asm__ volatile("mfence" ::: "memory");
    if (q[2*slot]!=uint32_t(addr) || q[2*slot+1]!=high) return false;
    for (unsigned i=0;i<count;++i) if (pb[i]!=packet.data[i]) return false;
    auto* state=w.page(root-2*vram::span);
    if (!state || state[put_index]!=slot || io.expired()) return false;
    const bool verbose=step<2 || (step>=rect_step && step<total+2);
    if (!sample(!verbose ? nullptr : step ? "CHRAM before copy GPPut:" : "CHRAM before marker GPPut:")) {
        io.progress("CHRAM blocked GPFIFO entry:",step);
        return false;
    }
    if (!step) c.submitted=true;
    else c.copy_sent=true;
    state[put_index]=put;
    __asm__ volatile("mfence" ::: "memory");
    if (state[put_index]!=put) return false;
    const uint64_t start=io.cycles();
    io.doorbell(bell);
    sample(!verbose ? nullptr : step ? "CHRAM after copy doorbell:" : "CHRAM after marker doorbell:");
    if (pending) {
        *pending={start,step,value};
        return true;
    }
    return complete(t,io,w,sample,{start,step,value});
}
template<class IO,class Window,class Sample>
static bool run_suite(rm::Trace& t,IO& io,Window& w,Sample sample) {
    auto& c=t.channel;
    const auto bell=doorbell_word(c);
    const uint64_t per_ms=io.cycles_per_ms();
    if (per_ms<1000 || per_ms>100000000) return false;
    if (c.completed!=rm::disable_step || c.pending || c.status || c.submitted || !bell ||
        t.client!=rm::Client::allocated || t.requests!=rm::fifo_base+rm::disable_step || t.requests!=t.replies ||
        !t.vram.verified || !vram::check(t,w,false) || io.expired()) return false;
    const auto root=t.vram.root;
    if (!inspect_userd(io,w,root,0)) return false;
    for (unsigned step=0;step<total;++step) {
        if (step==2) io.checkpoint("7C [28a] sixteen 24 KiB transfers");
        if (step==rect_step) io.checkpoint("7D [28b] pitched rectangle copies");
        if (step==fill_step) io.checkpoint("7D [28c] solid fills");
        io.progress("GPFIFO entry:",step);
        const unsigned value=step ? done+step-1 : entered;
        const auto packet=encode(step,value);
        if (!execute(t,io,w,sample,step,packet,value)) return false;
        auto* data=w.page(root+vram::span);
        if (!data) return false;
        unsigned bad=0;
        if (!matches(data,bad,step,value)) {
            io.progress("First mismatch byte offset:",bad);
            io.progress("Expected:",reference[bad/4]);
            io.progress("Observed:",data[bad/4]);
            return false;
        }
        if (!step) c.marker_seen=true;
        c.verified_entries=step+1;
        if (step+1==rect_step) io.checkpoint("7C PASS: 4 KiB baseline and 16 large copies verified");
        if (step+1==fill_step) io.checkpoint("7D pitched copies verified");
        if (step+1==total) io.checkpoint("7D solid fills verified");
    }
    return true;
}
}
