#include <cassert>
#include <cstdio>
#include <climits>
#include "src/arch/tsc_frequency.h"
#include "src/gui/boot_splash_timing.h"
int main(){
    timing::TscFrequency frequency;unsigned calls=0;
    // QEMU max's unsupported 0x15/0x16 must never be queried: their alias
    // can contain XSAVE sizes that accidentally resemble a valid ratio.
    auto unsupported=[&](uint32_t leaf,uint32_t subleaf){++calls;assert(subleaf==0);return leaf==0?timing::CpuidRegisters{0xd,0,0,0}:timing::CpuidRegisters{7,832,832,0};};
    assert(frequency.get(unsupported)==3000000000ull&&calls==1);
    auto ratio=[](uint32_t leaf,uint32_t subleaf){assert(subleaf==0);return leaf==0?timing::CpuidRegisters{0x16,0,0,0}:timing::CpuidRegisters{2,250,24000000,0};};
    assert(frequency.get(ratio)==3000000000ull);
    for(unsigned part=0;part<3;++part){auto missing=[&](uint32_t leaf,uint32_t subleaf){assert(subleaf==0);if(!leaf)return timing::CpuidRegisters{0x16,0,0,0};
        return timing::CpuidRegisters{part==0?0u:2u,part==1?0u:250u,part==2?0u:24000000u,0};};assert(frequency.get(missing)==3000000000ull);}
    assert(frequency.get([](uint32_t leaf,uint32_t){return !leaf?timing::CpuidRegisters{0x16,0,0,0}:timing::CpuidRegisters{1,UINT_MAX,UINT_MAX,0};})==3000000000ull);
    assert(frequency.publish(2400000000ull));calls=0;assert(frequency.get(unsupported)==2400000000ull&&!calls);
    assert(!frequency.publish(0)&&!frequency.publish(UINT64_MAX)&&frequency.get(unsupported)==2400000000ull);
    uint64_t last=100;uint32_t phase=192;
    assert(!boot_splash_advance(109,last,10,phase)&&phase==192&&last==100);
    assert(boot_splash_advance(115,last,10,phase)&&phase==198&&last==110);
    assert(boot_splash_advance(140,last,10,phase)&&phase==216&&last==140);
    assert(!boot_splash_advance(130,last,10,phase)&&phase==216&&last==130);
    assert(!boot_splash_advance(130,last,0,phase));
    last=0;phase=0;for(uint64_t now=1;now<=1000000;++now)boot_splash_advance(now,last,10000,phase);
    assert(last==1000000&&phase==(100*6)%256);
    last=0;phase=0;assert(boot_splash_advance(1000000,last,10000,phase)&&phase==(100*6)%256);
    puts("PASS: supported CPUID/subleaf gates, XSAVE alias rejection, ratio bounds, calibrated deadlines, splash pacing/catch-up/fractional time and stale timestamp protection");
}
