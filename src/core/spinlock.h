#ifndef WYZAR_SPINLOCK_H
#define WYZAR_SPINLOCK_H
#include <stdint.h>

// Recursive only for the same CPU while local interrupts/preemption are off.
// Distinct CPUs must use distinct nonzero IDs. Depth belongs to the owner and
// is published by the release of owner. Never sleep or schedule while held.
struct RecursiveSpinLock {
    uint32_t owner=0,depth=0;
    void lock(uint32_t id){
        if(__atomic_load_n(&owner,__ATOMIC_RELAXED)==id){++depth;return;}
        for(;;){
            uint32_t empty=0;
            if(__atomic_compare_exchange_n(&owner,&empty,id,false,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))break;
            while(__atomic_load_n(&owner,__ATOMIC_RELAXED))__asm__ volatile("pause");
        }
        depth=1;
    }
    void unlock(){if(--depth==0)__atomic_store_n(&owner,0u,__ATOMIC_RELEASE);}
};
#endif
