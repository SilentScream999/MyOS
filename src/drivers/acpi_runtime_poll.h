#pragma once
#include <stdint.h>

// Keep the cheap EC status check responsive, without executing idle HKEY
// AML and scanning every GPE bank at keyboard-poll frequency.
struct AcpiRuntimePoll {
    uint64_t sci_at=0,hkey_at=0;
    bool dispatch(uint64_t now,bool interrupt){
        if(!interrupt&&now<sci_at)return false;
        sci_at=now+250;return true;
    }
    bool hkey(uint64_t now,bool query){
        if(!query&&now<hkey_at)return false;
        hkey_at=now+500;return true;
    }
};
