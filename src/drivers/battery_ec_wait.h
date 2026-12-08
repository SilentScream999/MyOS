#ifndef WYZAR_BATTERY_EC_WAIT_H
#define WYZAR_BATTERY_EC_WAIT_H
#include <stdint.h>
// Keep the common fast reply cheap, but relinquish the CPU for a slow EC.
template<class Read,class Clock,class Spin,class Sleep>
static bool battery_ec_wait(Read read,unsigned mask,unsigned expected,Clock clock,Spin spin,Sleep sleep){
    uint64_t begin=clock();
    for(;;){
        // Always inspect hardware after rescheduling. Another kernel task may
        // keep us off CPU past the deadline while the EC reply is already ready.
        if((read()&mask)==expected)return true;
        uint64_t elapsed=clock()-begin;
        if(elapsed>=20000000)return false;
        if(elapsed<50000)spin();else sleep();
    }
}
#endif
