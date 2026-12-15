#ifndef WYZAR_TSC_FREQUENCY_H
#define WYZAR_TSC_FREQUENCY_H
#include <stdint.h>

namespace timing {
struct CpuidRegisters {uint32_t a,b,c,d;};
struct TscFrequency {
    uint64_t calibrated=0;
    static constexpr uint64_t fallback=3000000000ull;
    static bool valid(uint64_t hz){return hz>=1000000ull&&hz<=100000000000ull;}
    bool publish(uint64_t hz){if(!valid(hz))return false;__atomic_store_n(&calibrated,hz,__ATOMIC_RELEASE);return true;}
    template<class Read> uint64_t get(Read cpuid)const{
        uint64_t hz=__atomic_load_n(&calibrated,__ATOMIC_ACQUIRE);if(hz)return hz;
        // Unsupported basic leaves can alias the highest supported leaf.
        // In QEMU's XSAVE-capable CPU that can look like a tiny clock ratio.
        if(cpuid(0,0).a<0x15)return fallback;
        auto ratio=cpuid(0x15,0);
        if(!ratio.a||!ratio.b||!ratio.c)return fallback;
        hz=(uint64_t)ratio.c*ratio.b/ratio.a;
        return valid(hz)?hz:fallback;
        // CPUID.16 is CPU base MHz, not an authoritative TSC frequency.
    }
};
}
#endif
