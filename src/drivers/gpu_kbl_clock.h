#pragma once
#include <stdint.h>

// KBL RP_STATE_CAP is in 50 MHz units. RPNSWREQ[31:23] uses 50/3 MHz.
// Only the compositor owns the request while a synchronous batch is active.
struct KblClockRequest {
    static constexpr uint32_t reg=0xa008, mask=0xff800000u;
    unsigned min_mhz=0,nominal_mhz=0,max_mhz=0,ratio=0;
    unsigned base_ratio=0,high_frames=0,low_frames=0;
    uint32_t saved=0;
    bool owned=false,qualified=false,fault=false;

    bool configure(uint32_t caps,uint32_t inherited){
        unsigned low=(caps>>16)&255,mid=(caps>>8)&255,high=caps&255;
        if(!low||low>mid||mid>high||high*3>511||inherited==UINT32_MAX)return false;
        min_mhz=low*50;nominal_mhz=mid*50;max_mhz=high*50;
        unsigned current=inherited>>23;
        ratio=mid*3>current?mid*3:high*3;
        base_ratio=ratio;
        return ratio>current;
    }
    // Charge synchronous blit/render time only. Leave time for composition
    // and flip setup before the compositor's next refresh deadline.
    void finish_frame(uint64_t work,uint64_t period){
        if(!qualified||!period)return;
        if(!work){
            ratio=base_ratio;
            high_frames=low_frames=0;
            return;
        }
        if(work>period*7/10){
            low_frames=0;
            if(++high_frames>=2||work>=period){
                unsigned next=ratio+6; // 100 MHz in KBL request units
                unsigned ceiling=max_mhz*3/50;
                ratio=next<ceiling?next:ceiling;
                high_frames=0;
            }
        }else if(work<period/2){
            high_frames=0;
            if(++low_frames>=16){
                ratio=ratio>base_ratio+3?ratio-3:base_ratio;
                low_frames=0;
            }
        }else{
            high_frames=low_frames=0;
        }
    }
    template<class IO> bool release(IO& io){
        if(!owned)return true;
        for(unsigned attempt=0;attempt<2;++attempt){
            io.write(reg,saved);
            if(io.read(reg)==saved){owned=false;return true;}
        }
        fault=true;qualified=false;
        return false;
    }
    template<class IO> bool raise(IO& io){
        if(owned||fault||!ratio)return false;
        saved=io.read(reg);
        if(saved==UINT32_MAX||(saved>>23)>=ratio)return false;
        uint32_t request=(saved&~mask)|(ratio<<23);
        owned=true;io.write(reg,request);
        if(io.read(reg)==request)return true;
        fault=true;qualified=false;release(io);return false;
    }
};
