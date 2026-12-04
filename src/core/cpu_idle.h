#ifndef WYZAR_CPU_IDLE_H
#define WYZAR_CPU_IDLE_H
#include <stdint.h>

// End a halt interval at interrupt entry, before the handler can switch tasks.
// Finishing the old halt again after its task resumes must not count other work.
struct CpuIdleClock {
    uint64_t started=0;
    bool halted=false;
    void begin(uint64_t now) {
        __atomic_store_n(&started,now,__ATOMIC_RELAXED);
        __atomic_store_n(&halted,true,__ATOMIC_RELAXED);
    }
    uint64_t end(uint64_t now) {
        if (!__atomic_load_n(&halted,__ATOMIC_RELAXED)) return 0;
        __atomic_store_n(&halted,false,__ATOMIC_RELAXED);
        return now-__atomic_load_n(&started,__ATOMIC_RELAXED);
    }
};
// One clock shared by scheduled tasks. Each checkpoint charges the outgoing
// task, while resume skips a halt interval before interrupt work begins.
struct CpuTaskClock {
    uint64_t accounted_at=0;
    void resume(uint64_t now) { accounted_at=now; }
    uint64_t charge(uint64_t now) {
        uint64_t elapsed=now-accounted_at;
        accounted_at=now;return elapsed;
    }
};
struct CpuUsageSample {
    uint64_t total=0,idle=0;
    uint32_t percent=0;
    bool initialized=false;
    void update(uint64_t now,uint64_t accumulated_idle,uint64_t interval) {
        if (!initialized) { total=now; idle=accumulated_idle; initialized=true; return; }
        uint64_t elapsed=now-total;
        if (!interval || elapsed<interval) return;
        uint64_t idle_ticks=accumulated_idle-idle;
        if (idle_ticks>elapsed) idle_ticks=elapsed;
        percent=(uint32_t)((elapsed-idle_ticks)*100/elapsed);
        total=now; idle=accumulated_idle;
    }
};
#endif
