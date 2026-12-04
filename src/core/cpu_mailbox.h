#ifndef WYZAR_CPU_MAILBOX_H
#define WYZAR_CPU_MAILBOX_H
#include <stdint.h>

// One producer owns a submitted job until finish(). A release/acquire pair
// publishes its arguments; the reverse pair publishes its output. No allocation,
// scheduling or volatile-based synchronization. The callback cannot block.
struct alignas(64) CpuMailbox {
    enum State:uint32_t { Idle,Preparing,Ready,Running,Done };
    uint32_t state=Idle;
    void (*function)(void*)=nullptr;
    void* argument=nullptr;
    uint64_t completed=0;

    bool submit(void (*fn)(void*),void* arg) {
        if(!fn)return false;
        uint32_t expected=Idle;
        if(!__atomic_compare_exchange_n(&state,&expected,Preparing,false,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))return false;
        function=fn;argument=arg;
        __atomic_store_n(&state,Ready,__ATOMIC_RELEASE);
        return true;
    }
    bool run() {
        uint32_t expected=Ready;
        if(!__atomic_compare_exchange_n(&state,&expected,Running,false,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))return false;
        function(argument);
        ++completed;
        __atomic_store_n(&state,Done,__ATOMIC_RELEASE);
        return true;
    }
    bool done() const {return __atomic_load_n(&state,__ATOMIC_ACQUIRE)==Done;}
    void finish() {__atomic_store_n(&state,Idle,__ATOMIC_RELEASE);}
};
#endif
