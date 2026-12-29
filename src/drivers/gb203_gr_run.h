#pragma once
#include "gb203_gr.h"
namespace nvidia::gr {
constexpr unsigned userd_put=(4096+2*512+0x8c)/4;
static unsigned route(const uint8_t* data,unsigned list,unsigned base,unsigned token) {
    if (load(data) || !load(data+4) || load(data+4)>32 || data[8]>1 ||
        list>=127 || base<0xd00000 || base>=0xd20000 || (base&0x3ff) ||
        (token&0xfff)!=2 || (token&~0x407f0fffU)) return 0;
    const unsigned id=(token>>16)&127;
    if ((id || (token>>30)) && id!=list) return 0;
    unsigned addr=0;
    for (unsigned i=0;i<load(data+4);++i) {
        auto* e=data+12+100*i;
        if (load(e+12)!=list || load(e+44)!=base) continue;
        const unsigned chram=load(e+56);
        if (chram<0xc00000 || chram>=0xd00000 || (chram&4095) ||
            (addr && addr!=chram)) return 0;
        addr=chram;
    }
    return addr ? addr+8 : 0;
}
template<class Window,class IO,class Sample,class Safe>
static bool run_shader(Window& w,IO& io,uint64_t root,unsigned bell,Sample sample,Safe safe) {
    const uint64_t rate=io.cycles_per_ms();
    if (rate<1000 || rate>100000000 || !safe()) return false;
    Qmd q{},frame{};
    q.build();
    frame.build(true);
    auto* data=w.page(root+span);
    if (!data) return false;
    for (unsigned i=0;i<span/4;++i) data[i]=image(i,q,frame);
    __asm__ volatile("mfence" ::: "memory");
    for (unsigned i=0;i<span/4;++i) if (data[i]!=image(i,q,frame)) return false;
    io.checkpoint("9B code, QMD and output guards staged");
    for (unsigned j=0;j<3;++j) {
        const bool gradient=j==2;
        const auto packet=j ? dispatch(gradient) : channel::encode(0,0);
        const unsigned slot=(gradient ? gradient_release : release)/4;
        const uint64_t target=gradient ? gradient_signal : signal;
        if (gradient && (data[slot] || data[slot+1] || data[slot-1]!=guard || data[slot+2]!=guard))
            return false;
        const auto addr=vram::push_va+j*128;
        auto* fifo=w.page(root-span);
        if (!fifo || fifo[2*j] || fifo[2*j+1] || packet.count>32) return false;
        auto* pb=fifo+1024+j*32;
        for (unsigned i=0;i<packet.count;++i) pb[i]=packet.data[i];
        const unsigned high=(packet.count<<10)|uint32_t(addr>>32);
        fifo[j*2]=uint32_t(addr); fifo[j*2+1]=high;
        __asm__ volatile("mfence" ::: "memory");
        if (fifo[j*2]!=uint32_t(addr) || fifo[j*2+1]!=high) return false;
        for (unsigned i=0;i<packet.count;++i) if (pb[i]!=packet.data[i]) return false;
        auto* user=w.page(root-2*span);
        if (!user || user[userd_put]!=j || !safe() || !sample()) return false;
        io.checkpoint(gradient ? "9C dispatching 80 x 1440 warps" :
                      j ? "9B submitting one SM120 warp" : "9B testing GR parser marker");
        user[userd_put]=j+1;
        __asm__ volatile("mfence" ::: "memory");
        if (user[userd_put]!=j+1) return false;
        io.doorbell(bell);
        data=w.page(root+span);
        if (!data) return false;
        const auto start=io.cycles();
        bool completed=false;
        for (unsigned i=0;i<1000000 && !io.expired() && io.cycles()-start<rate*500;++i) {
            if (j ? (data[slot]==uint32_t(target) && data[slot+1]==uint32_t(target>>32))
                  : data[channel::marker/4]==channel::entered) {
                completed=true;
                break;
            }
            __asm__ volatile("pause");
        }
        io.progress(gradient ? "9C gradient wait us:" : "9B.1 completion wait us:",(io.cycles()-start)/(rate/1000));
        if (!completed) io.checkpoint("GR completion wait expired");
        if (!j) {
            io.progress("9B marker:",data[channel::marker/4]);
            if (!completed || data[channel::marker/4]!=channel::entered) return false;
        } else if (gradient) {
            io.progress("9C release low:",data[slot]);
            io.progress("9C release high:",data[slot+1]);
            if (!completed || data[slot-1]!=guard || data[slot+2]!=guard || !output(data,io)) return false;
        } else {
            const bool valid=output(data,io);
            if (!completed || !valid) return false;
        }
        if (!sample()) return false;
        if (j==1) io.checkpoint("9B.1 PASS: all 32 lanes, release and guards match");
    }
    io.checkpoint("9C gradient released, pixel verification pending");
    return true;
}
template<class IO,class Window,class Bar,class Safe,class Animate>
static State activate(fw::BootBlock& block,IO& io,Trace& t,const Plan& plan,Window& w,Bar& bar,
                      Safe safe,uint64_t golden_pa,uint64_t user_pa,bool& passed,Animate animate) {
    auto& g=t.graphics;
    State status=State::answered;
    auto call=[&](FifoOp op,auto fill) {
        status=rpc(block,io,t,op,fill);
        return status==State::answered && !g.status;
    };
    auto empty=[](uint8_t*){};
    passed=false;
    if (!g.isolated || !plan.used || !t.vram.verified || t.vram.completed!=3 ||
        !safe() || !golden_pa || !user_pa ||
        (golden_pa>user_pa ? golden_pa-user_pa : user_pa-golden_pa)<channel::method_limit) return State::failed;
    io.checkpoint("9A querying GR method buffer size");
    if (!call(fifo_ops[0],empty)) return status;
    t.channel.method_size=load(g.response);
    io.progress("9A method buffer bytes:",t.channel.method_size);
    t.channel.method_pa=golden_pa;
    if (!channel::method_valid(t.channel)) return status;
    t.channel.method_pa=user_pa;
    if (!channel::method_valid(t.channel)) return status;
    io.checkpoint("9A creating unscheduled golden channel");
    if (!safe() || !call(alloc(device_id,golden,0xca6f,368),
                         [&](uint8_t* p){ channel_args(p,t,true,golden_pa); })) return status;
    if (!call(ctrl(subdevice_id,promote,560),[&](uint8_t* p){plan.encode(p,true);})) return status;
    io.checkpoint("9A initializing graphics context with CE97");
    if (!call(alloc(golden,three_d,0xce97,0),empty)) return status;
    io.checkpoint("9A CE97 allocated, preparing user compute channel");
    if (!safe() || !call(fifo_ops[1],[](uint8_t* p){put(p+8,va_handle); put(p+12,1);}) ||
        !call(fifo_ops[2],[&](uint8_t* p){channel_args(p,t,false,user_pa);}) ||
        !call(fifo_ops[3],[](uint8_t* p){put(p,1);}) ||
        !call(ctrl(subdevice_id,promote,560),[&](uint8_t* p){plan.encode(p,false);}) ||
        !call(alloc(channel_id,compute,0xcec0,0),empty)) return status;
    io.checkpoint("9A CEC0 allocated, checking GR route");
    if (!call(fifo_ops[4],empty)) return status;
    const auto token=load(g.response);
    io.progress("9A GR token:",token);
    if (!call(fifo_ops[5],[](uint8_t* p){
            put(p,1); put(p+336,UINT32_MAX); put(p+672,UINT32_MAX);
        })) return status;
    const unsigned base=load(g.response+336),list=load(g.response+672);
    io.progress("9A GR PRI:",base);
    io.progress("9A GR runlist:",list);
    if (load(g.response)!=1 || !call(fifo_ops[6],empty)) return status;
    channel::ChannelSamples samples{};
    samples.offset=route(g.response,list,base,token);
    io.progress("9A GR CHRAM register:",samples.offset);
    if (!samples.offset) { io.checkpoint("9A unsupported GR route, no scheduling"); return status; }
    samples.read(bar,io,"9A before scheduling:");
    if (!samples.disabled() || !safe()) return status;
    if (!call(fifo_ops[enable_step],[](uint8_t* p){p[0]=1;})) return status;
    g.scheduled=true;
    bool match=false;
    if (samples.confirm(bar,io,true)) {
        io.checkpoint("9A PASS: user compute channel enabled");
        auto sample=[&] { samples.read(bar,io,"9B GR state:"); return samples.active(); };
        match=run_shader(w,io,t.vram.root,0x40000002u|(list<<16),sample,safe);
    }
    if (match) match=animate(call,0x40000002u|(list<<16),samples);
    if (g.pending || status!=State::answered) return status;
    // Attempt removal even if parser fetch, launch or verification failed.
    io.checkpoint("9A disabling compute channel");
    if (!call(fifo_ops[disable_step],empty)) return status;
    g.scheduled=!samples.confirm(bar,io,false);
    samples.report(io);
    passed=match && !g.scheduled && !g.copy_scheduled && !(samples.seen&0x1030);
    io.progress("9A disable confirmed:",!g.scheduled);
    return status;
}
}
