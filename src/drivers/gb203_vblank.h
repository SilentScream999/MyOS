#pragma once
#include "../arch/pci_msi.h"

namespace nvidia::gr {
// R570 intr_gb202.c, dev_ctrl_defines.h and GB100 dev_vm.h. DISP_LOW
// 178 is bit 18 of leaf 5 in subtree 2, never an x86 vector.
namespace vb {
constexpr unsigned latch=0x611800,enable=0x611ef0,retrigger=0x611f34;
constexpr unsigned top=0xb81608,top_clear=0xb81610,leaf=0xb81014;
constexpr unsigned allow=0xb81214,block=0xb81414,bit=1u<<18,tree=4u;
constexpr unsigned samples=6;
struct SavedMsi {
    unsigned cap=0,control=0,address=0,high=0,data=0,mask=0;
    unsigned data_reg() const { return cap+((control&128)?12:8); }
    template<class C> bool capture(C& c) {
        if (c.r16(4)!=7 || !(c.r16(6)&16)) return false;
        unsigned at=c.r32(0x34)&255;
        uint64_t seen=0;
        for (;at;) {
            if (at<64 || at>252 || at%4) return false;
            const auto flag=1ull<<((at-64)/4);
            if (seen&flag) return false;
            seen|=flag;
            const auto value=c.r32(at);
            if (value==UINT32_MAX || ((value&255)==17 && (value>>31))) return false;
            if ((value&255)==5) {
                if (cap || (value&0x10000)) return false;
                cap=at;
                control=value>>16;
            }
            at=(value>>8)&255;
        }
        if (!cap || data_reg()+((control&256)?12:4)>256) return false;
        address=c.r32(cap+4);
        if (control&128) high=c.r32(cap+8);
        data=c.r16(data_reg());
        if (control&256) {
            mask=c.r32(data_reg()+4);
            if (c.r32(data_reg()+8)) return false;
        }
        return true;
    }
    template<class C> bool restore(C& c) const {
        c.w16(cap+2,control);
        if (c.r16(cap+2)!=control) return false;
        c.w32(cap+4,address);
        if (control&128) c.w32(cap+8,high);
        c.w16(data_reg(),data);
        if (control&256) c.w32(data_reg()+4,mask);
        return c.r32(cap+4)==address && (!(control&128) || c.r32(cap+8)==high) &&
            c.r16(data_reg())==data && (!(control&256) || c.r32(data_reg()+4)==mask) &&
            c.r16(4)==7;
    }
};
struct Probe {
    unsigned count=0,stray=0,armed=0;
    uint64_t when[samples]{};
    template<class Reg> static bool idle(Reg& reg) {
        return !reg.read(enable) && !reg.read(top) && !reg.read(allow-4) &&
               !reg.read(allow) && !(reg.read(leaf)&bit) && reg.read(latch)!=UINT32_MAX;
    }
    // Close the subtree on every delivery, including a spurious message.
    // Only the worker may rearm. Never acknowledge another engine.
    template<class Reg> void interrupt(Reg& reg,uint64_t now) {
        if (!__atomic_exchange_n(&armed,0u,__ATOMIC_ACQ_REL)) return;
        reg.write(top_clear,tree);
        const auto pending=reg.read(leaf),head=reg.read(latch);
        reg.write(enable,0);
        if (pending==UINT32_MAX || head==UINT32_MAX || !(pending&bit) || !(head&2) || count>=samples) {
            __atomic_add_fetch(&stray,1u,__ATOMIC_RELEASE);
            return;
        }
        reg.write(latch,2);
        reg.write(leaf,bit);
        when[count]=now;
        __atomic_add_fetch(&count,1u,__ATOMIC_RELEASE);
    }
    template<class Reg,class Clock> bool measure(Reg& reg,Clock& clock,unsigned period=5000) {
        const auto rate=clock.cycles_per_ms();
        if (period<4950 || period>17000 || rate<1000 || rate>100000000 || !idle(reg)) return false;
        const uint64_t budget=uint64_t(rate)*(samples+3)*period/1000;
        const auto begin=clock.cycles();
        reg.write(allow,bit);
        if (reg.read(allow)==bit) for (unsigned i=0;i<samples;++i) {
            reg.write(latch,2);
            reg.write(enable,2);
            if (reg.read(enable)!=2) break;
            __atomic_store_n(&armed,1u,__ATOMIC_RELEASE);
            reg.write(top,tree);
            reg.write(retrigger,1);
            while (__atomic_load_n(&count,__ATOMIC_ACQUIRE)==i &&
                   !__atomic_load_n(&stray,__ATOMIC_ACQUIRE) && clock.cycles()-begin<budget)
                __asm__ volatile("pause");
            if (__atomic_load_n(&count,__ATOMIC_ACQUIRE)!=i+1 || clock.cycles()-begin>=budget) break;
        }
        reg.write(top_clear,tree);
        reg.write(enable,0);
        reg.write(block,bit);
        __atomic_store_n(&armed,0u,__ATOMIC_RELEASE);
        if (reg.read(latch)&2) reg.write(latch,2);
        if (reg.read(leaf)&bit) reg.write(leaf,bit);
        if (count!=samples || stray) return false;
        for (unsigned i=1;i<samples;++i) {
            if (when[i]<=when[i-1]) return false;
            const auto dt=(when[i]-when[i-1])*1000/rate;
            if (dt+250<period || dt>period+250) return false;
        }
        return true;
    }
};
}
}
