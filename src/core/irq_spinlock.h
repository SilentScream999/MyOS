#ifndef WYZAR_IRQ_SPINLOCK_H
#define WYZAR_IRQ_SPINLOCK_H
#include "spinlock.h"
#include "cpu_local.h"
struct IrqSpinGuard {
    RecursiveSpinLock& lock;
    uint64_t flags;
    explicit IrqSpinGuard(RecursiveSpinLock& mutex):lock(mutex){
        __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
        lock.lock(cpu_local().index+1);
    }
    ~IrqSpinGuard(){
        lock.unlock();
        __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
    }
    IrqSpinGuard(const IrqSpinGuard&)=delete;
    IrqSpinGuard& operator=(const IrqSpinGuard&)=delete;
};
#endif
