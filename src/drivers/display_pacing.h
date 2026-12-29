#pragma once
#include <stdint.h>

namespace display_pacing {
// A period belongs to the active scanout. Software fallback never
// inherits a period from a driver that relinquished the display.
constexpr bool supported(unsigned us) { return us>=4950 && us<=17000; }
constexpr unsigned hz(unsigned us) {
    return supported(us) ? (1000000u+us/2)/us : 0;
}
constexpr uint64_t interval(uint64_t tsc,bool intel,unsigned intel_us,bool native,unsigned native_us) {
    if (intel) return supported(intel_us) ? (tsc*intel_us+500000)/1000000 : tsc/60;
    if (native && native_us>=4950 && native_us<=34000)
        return (tsc*native_us+500000)/1000000;
    return tsc/60;
}
// Reject a missed wrap or a discontinuous counter even if the average
// alone happens to land on a plausible refresh rate.
struct Samples {
    uint64_t last=0;
    unsigned count=0,low=~0u,high=0,total=0;
    bool add(uint64_t now,uint64_t per_ms) {
        if (per_ms<1000 || per_ms>100000000 || !now || count>=5) return false;
        if (count) {
            if (now<=last || now-last>per_ms*20) return false;
            const unsigned us=((now-last)*1000+per_ms/2)/per_ms;
            if (us<4500 || us>18000) return false;
            if (us<low) low=us;
            if (us>high) high=us;
            total+=us;
        }
        last=now;
        ++count;
        return true;
    }
    unsigned period(unsigned jitter_us=200) const {
        const unsigned mean=(total+2)/4;
        return count==5 && high-low<=jitter_us && supported(mean) ? mean : 0;
    }
};
struct PipeClock {
    Samples samples{};
    unsigned previous=0,period_us=0;
    void reset() { *this={}; }
    void latch(unsigned counter,uint64_t tick,uint64_t tsc) {
        if (samples.count && counter-previous!=1) samples={};
        previous=counter;
        if (!samples.add(tick,tsc/1000)) { samples={}; return; }
        if (samples.count==5) {
            // Scheduler observations are coarser than a direct raster poll.
            const auto us=samples.period(1800);
            if (us) period_us=us;
            samples={};
        }
    }
};
constexpr bool owns_boot_display(unsigned count,unsigned pci_id,uint64_t bar,uint64_t boot) {
    return count==1 && pci_id==0x2c0210de && bar && boot==bar;
}
}
