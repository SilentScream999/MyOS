#pragma once
#include <stdint.h>

// Retry a known connected root device after its wake-time descriptor failed.
// A skipped/ineligible port never consumes another device's retry budget.
struct UsbWakeRetry {
    unsigned attempts=0;
    bool take(uint64_t elapsed_ms,bool eligible){
        constexpr unsigned after[]={500,1500,3000};
        if(!eligible||attempts==3||elapsed_ms<after[attempts])return false;
        ++attempts;return true;
    }
};
