#ifndef WYZAR_KERNEL_GATE_H
#define WYZAR_KERNEL_GATE_H
#include "cpu_local.h"
#include "stall_metrics.h"

// One kernel execution stream, with userspace allowed to run on another CPU.
// Ownership follows the CPU across kernel task switches, not a suspended C++
// scope. Entry/exit and idle transitions call these with interrupts excluded.
// A FIFO ticket prevents a rendering CPU repeatedly starving interrupt service.
struct KernelGate {
    uint32_t next=0,serving=0,owner=0;
    bool enabled=false;
    uint64_t entry_site=0;
};
static KernelGate g_kernel_gate;
static void (*g_kernel_wait_poll)()=nullptr;
static uint32_t (*g_kernel_gate_pid)()=nullptr;

// Optional, gate-serialized diagnostic. Only the current owner may install,
// call or clear the observer. Split ownership at task switches so a long
// kernel visit is not charged entirely to the task that releases the gate.
using GateObserver=void(*)(bool wait,unsigned cpu,uint64_t begin,uint64_t end);
static GateObserver g_gate_observer=nullptr;
static uint64_t g_gate_slice=0;
static inline void kernel_gate_switch(){
    if(!g_gate_observer)return;
    const auto now=stall_clock();
    g_gate_observer(false,cpu_local().index,g_gate_slice,now);
    g_gate_slice=now;
}
static bool kernel_gate_contended(){
    return __atomic_load_n(&g_kernel_gate.next,__ATOMIC_RELAXED)-
           __atomic_load_n(&g_kernel_gate.serving,__ATOMIC_RELAXED)>1;
}
extern "C" __attribute__((used)) void kernel_gate_enter(){
    if(!__atomic_load_n(&g_kernel_gate.enabled,__ATOMIC_ACQUIRE))return;
    uint32_t id=cpu_local().index+1;
    if(__atomic_load_n(&g_kernel_gate.owner,__ATOMIC_RELAXED)==id)return;
    cpu_local().kernel_waiting=true;
    uint64_t started=stall_clock();
    uint32_t ticket=__atomic_fetch_add(&g_kernel_gate.next,1u,__ATOMIC_RELAXED);
    while(__atomic_load_n(&g_kernel_gate.serving,__ATOMIC_ACQUIRE)!=ticket){
        // Shootdowns must be acknowledged even while waiting with IF=0.
        // The hook accesses only permanently mapped per-CPU control storage.
        if(g_kernel_wait_poll)g_kernel_wait_poll();
        __asm__ volatile("pause");
    }
    __atomic_store_n(&g_kernel_gate.owner,id,__ATOMIC_RELAXED);
    uint64_t acquired=stall_clock();
    g_cpu_stalls[id-1].gate_wait.add(acquired-started);
    g_cpu_stalls[id-1].gate_started=acquired;
    if(g_gate_observer){
        g_gate_slice=acquired;
        g_gate_observer(true,id-1,started,acquired);
    }
    g_kernel_gate.entry_site=(uint64_t)__builtin_return_address(0);
    kernel_stall_record(STALL_GATE_WAIT,id-1,g_kernel_gate_pid?g_kernel_gate_pid():UINT32_MAX,
        g_kernel_gate.entry_site,started,acquired);
    cpu_local().kernel_waiting=false;
}
static void kernel_gate_release(uint64_t interrupted_rip){
    if(!__atomic_load_n(&g_kernel_gate.enabled,__ATOMIC_RELAXED))return;
    if(__atomic_load_n(&g_kernel_gate.owner,__ATOMIC_RELAXED)!=cpu_local().index+1)return;
    auto& stats=g_cpu_stalls[cpu_local().index];
    uint64_t now=stall_clock();stats.gate_hold.add(now-stats.gate_started);
    if(g_gate_observer)g_gate_observer(false,cpu_local().index,g_gate_slice,now);
    kernel_stall_record(STALL_GATE_HOLD,cpu_local().index,g_kernel_gate_pid?g_kernel_gate_pid():UINT32_MAX,
        g_kernel_gate.entry_site,stats.gate_started,now,interrupted_rip);
    __atomic_store_n(&g_kernel_gate.owner,0u,__ATOMIC_RELAXED);
    __atomic_fetch_add(&g_kernel_gate.serving,1u,__ATOMIC_RELEASE);
}
extern "C" __attribute__((used)) void kernel_gate_leave(){kernel_gate_release(0);}
static void kernel_gate_enable(uint64_t threshold=0){
    g_kernel_stall_threshold=threshold;
    __atomic_store_n(&g_kernel_gate.enabled,true,__ATOMIC_RELEASE);
    kernel_gate_enter();
}
#ifndef KERNEL_GATE_HOST_TEST
// Same handoff as a preemptible timer boundary, without waiting for the timer.
// Never drop the gate inside an IRQ-excluded allocator/VM/WM critical section.
static void kernel_gate_checkpoint(){
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0":"=r"(flags)::"memory");
    if(!(flags&(1u<<9)) || !kernel_gate_contended())return;
    __asm__ volatile("cli":::"memory");
    if(__atomic_load_n(&g_kernel_gate.owner,__ATOMIC_RELAXED)==cpu_local().index+1){
        kernel_gate_leave();kernel_gate_enter();
    }
    __asm__ volatile("sti":::"memory");
}
#endif
#endif
