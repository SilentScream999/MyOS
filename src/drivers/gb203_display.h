#pragma once
#include "gb203_motion.h"

namespace nvidia::gr {
// R570 NV2080_CTRL_CMD_INTERNAL_INTR_GET_KERNEL_TABLE. These are GPU
// interrupt vectors. The operating system must allocate its own MSI vector.
constexpr unsigned irq_query=0x20800a5c,irq_bytes=4+128*16+16;
struct DisplayRoutes {
    struct Route { bool seen=false; unsigned stall=0,nonstall=0; };
    Route display{},low{};
    bool decode(const uint8_t* data,unsigned size) {
        *this={};
        if (!data || size!=irq_bytes || load(data)>128) return false;
        DisplayRoutes parsed{};
        for (unsigned j=0;j<load(data);++j) {
            auto* e=data+4+16*j;
            const unsigned id=load(e)&65535;
            if (id!=2 && id!=176) continue; // DISP and DISP_LOW
            auto& r=id==2 ? parsed.display : parsed.low;
            if (r.seen) return false;
            r={true,load(e+8),load(e+12)};
        }
        *this=parsed;
        return true;
    }
    template<class IO>
    void report(IO& io) const {
        if (display.seen) {
            io.progress("15A DISP stall:",display.stall);
            io.progress("15A DISP nonstall:",display.nonstall);
        } else io.checkpoint("15A DISP absent");
        if (low.seen) {
            io.progress("15A DISP_LOW stall:",low.stall);
            io.progress("15A DISP_LOW nonstall:",low.nonstall);
        } else io.checkpoint("15A DISP_LOW absent");
    }
};

template<class Bar,class IO>
static void inspect_display(Bar& bar,IO& io) {
    if (!mode(bar)) return;
    // CA7D core ARMED mirror. Owner is in bits 3:0, hide in bit 8,
    // physical flip disable in bit 9. Do not touch the interrupt latch.
    io.progress("15A armed window 0 control:",bar(0x689000));
    io.progress("15A armed window 1 control:",bar(0x689080));
    io.progress("15A head 0 interrupt enable:",bar(0x611ef0));
}

// GR and CE4 sample different CHRAM pages on every safety check.
// Use permanent read-only mappings for the two observed registers.
// Always read the device again. Keep the dynamic route for other offsets.
template<class Fixed,class Dynamic>
struct StatusReader {
    Fixed& port;
    Dynamic& fallback;
    unsigned hits=0,other=0;
    unsigned operator()(unsigned reg) {
        if (reg==0xc00008 || reg==0xc1a00c) {
            ++hits;
            return port.read(reg);
        }
        ++other;
        return fallback(reg);
    }
};
static bool full_requested=false;
constexpr unsigned desktop_hz(unsigned period,bool requested,bool dedicated) {
    if (!display_pacing::supported(period)) return 0;
    const unsigned cap=requested && dedicated ? 200 : 100;
    const unsigned divisor=cap==100 && period<9950 ? 2 : 1;
    const unsigned rate=(1000000+period*divisor/2)/(period*divisor);
    return rate<cap ? rate : cap;
}
constexpr unsigned desktop_period(unsigned period,bool requested,bool dedicated) {
    if (!display_pacing::supported(period)) return 0;
    const unsigned base=period<5000 ? 5000 : period;
    return (!requested || !dedicated) && period<9950 ? 2*base : base;
}
// Wake close to the expected next snapshot. Short one-shot waits release
// the kernel gate. Long idle intervals use the regular scheduler.
constexpr unsigned handoff_wait(uint64_t begin,uint64_t now,uint64_t rate,unsigned period) {
    if (!begin || now<begin || rate<1000 || rate>100000000 ||
        !display_pacing::supported(period) || now-begin>rate*(period+2000)/1000) return 0;
    const unsigned age=(now-begin)*1000/rate;
    if (age+1100<period) return 0;
    if (age+100<period) return period-age-100;
    return 160;
}
// Estimate the compositor start line from the queued timestamp and a
// single latched head sample. Correct slowly across the refresh wrap.
struct PhaseLock {
    bool full=false,native=false;
    unsigned samples=0,near_target=0,skipped=0,peak=0;
    int correction(unsigned y,unsigned period,uint64_t begin,uint64_t now,uint64_t rate,bool multi=false) {
        if (y>=armed.lines() || !display_pacing::supported(period) ||
            (!native && (period<4950 || period>5050)) || !begin || now<begin ||
            rate<1000 || rate>100000000 || now-begin>rate*20) {
            ++skipped;
            return 0;
        }
        const unsigned age=((now-begin)*1000/rate)%period;
        const unsigned phase=(y*period/armed.lines()+period-age)%period;
        // At full refresh the previous lower half starts near line 15.
        // Leave 650 us for it to retire and 1.95 ms to prepare the next
        // upper half by line 795. Half rate keeps the longer lead time.
        // Native flips render a successor while the previous bank is
        // pending. Leave 2.9 ms after wrap for its notification, copy
        // and PUT before the next multi-pane snapshot is published.
        const unsigned target=full ? (native ? (multi ? 870 : 765) : 210) : 1220;
        const unsigned desired=full && native && period>5050 ?
            (armed.blank_start()*period/armed.lines()+period-(multi?2130u:2480u))%period :
            target*period/1500;
        int error=int(desired)-int(phase);
        if (error>int(period/2)) error-=int(period);
        if (error<-int(period/2)) error+=int(period);
        const unsigned magnitude=error<0 ? -error : error;
        ++samples;
        if (magnitude>peak) peak=magnitude;
        if (magnitude<=300) ++near_target;
        if (magnitude<=50) return 0;
        return error>560 ? 140 : error<-560 ? -140 : error/4;
    }
    template<class IO>
    void report(IO& io) const {
        io.progress("15A phase samples:",samples);
        io.progress("15A phase within 300 us:",near_target);
        io.progress("15A phase peak error us:",peak);
        io.progress("15A phase skipped:",skipped);
    }
};
}
