#pragma once
#include "../core/process_info.h"

namespace nvidia::monitor {
// Only the boot display is reported. Discovery alone never enables submissions.
static unsigned video_mib;
static bool owner;
constexpr bool supported(bool owns,bool ready,unsigned segment,unsigned requester,
                         uint64_t bar,unsigned mib,uint64_t w,uint64_t h,uint64_t pitch,unsigned bpp) {
    return owns && ready && !segment && requester==0x100 && bar==0xf800000000ULL &&
           mib==0x3faf && w==2560 && h==1440 && pitch==16384 && bpp==32;
}

// The presenter is the only producer. Never take the scheduler gate or wait
// for an interrupted writer on the compositor CPU.
struct Counters {
    uint64_t tick,render,copy,clock_tick;
    unsigned mhz,refresh,fps,flips;
};
struct Monitor {
    unsigned sequence;
    Counters current;
    void publish(const Counters& sample) {
        __atomic_add_fetch(&sequence,1u,__ATOMIC_ACQ_REL);
        transfer<true>(current,sample);
        __atomic_add_fetch(&sequence,1u,__ATOMIC_RELEASE);
    }
    template<bool write>
    static void transfer(Counters& out,const Counters& in) {
        auto field=[](auto& dest,const auto& src) {
            if constexpr(write) __atomic_store_n(&dest,src,__ATOMIC_RELAXED);
            else dest=__atomic_load_n(&src,__ATOMIC_RELAXED);
        };
        field(out.tick,in.tick); field(out.render,in.render); field(out.copy,in.copy);
        field(out.clock_tick,in.clock_tick); field(out.mhz,in.mhz);
        field(out.refresh,in.refresh); field(out.fps,in.fps); field(out.flips,in.flips);
    }
    GpuInfo read(uint64_t now,GpuDisplay& extra) const {
        GpuInfo out{};
        out.device=GPU_RTX5080;
        out.tick_ms=now;
        extra={video_mib,0,0,0};
        for (unsigned tries=0;tries<4;++tries) {
            unsigned begin=__atomic_load_n(&sequence,__ATOMIC_ACQUIRE);
            if (begin&1) continue;
            Counters c{};
            transfer<false>(c,current);
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if (begin!=__atomic_load_n(&sequence,__ATOMIC_RELAXED)) continue;
            if (!c.refresh || now>c.tick+1500) break;
            out.accelerated=out.timing_valid=1;
            out.tick_ms=c.tick;
            out.render_us=c.render;
            out.blit_us=c.copy;
            if (c.mhz && now<=c.clock_tick+1500) {
                out.clock_valid=1;
                out.actual_mhz=c.mhz;
            }
            extra={video_mib,c.refresh,c.fps,c.flips};
            break;
        }
        return out;
    }
};
static Monitor gpu{};
struct Sampler {
    Counters data{};
    uint64_t start=0;
    unsigned previous=0,clock_count=0;
    void update(uint64_t now,unsigned period_us,bool native,unsigned frames,
                uint64_t render,uint64_t copy,unsigned clocks,unsigned mhz) {
        if (clocks!=clock_count) {
            clock_count=clocks;
            data.mhz=mhz;
            data.clock_tick=now;
        }
        if (data.refresh && now-data.tick<100) return;
        if (!data.refresh) { start=now; previous=frames; }
        if (now-start>=1000) {
            data.fps=(uint64_t(frames-previous)*10000+(now-start)/2)/(now-start);
            start=now; previous=frames;
        }
        data.tick=now;
        data.render=render;
        data.copy=copy;
        data.flips=native;
        data.refresh=(1000000000u+period_us/2)/period_us;
        gpu.publish(data);
    }
};
}
