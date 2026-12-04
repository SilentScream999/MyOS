#ifndef WYZAR_CPU_LOCAL_H
#define WYZAR_CPU_LOCAL_H
#include <stdint.h>
#include "cpu_idle.h"
#include "process_info.h"
struct Task;
struct TSS;

// First three slots are an assembly ABI shared by interrupt/syscall entry.
// Kernel GS always points at this CPU's instance; user GS is kept separately
// in IA32_KERNEL_GS_BASE while the kernel runs. CPU indices are never task IDs.
struct alignas(64) CpuLocal {
    CpuLocal* self=nullptr;
    uint64_t kernel_stack_top=0,user_rsp_scratch=0;
    Task* current_task=nullptr;
    TSS* tss=nullptr;
    uint32_t slice_ticks=0,index=0;
    uint64_t idle_cycles=0;
    CpuIdleClock idle_clock{};
    CpuTaskClock task_clock{};
    uint64_t started_at=0,kernel_profile_until=0;
    KernelCpuInfo kernel_profile{};
    uint64_t test_nmis=0;
    bool scheduler_ready=false;
    uint64_t tlb_requested=0,tlb_acknowledged=0;
    uint32_t mapping_depth=0;
    bool mapping_dirty=false;
    bool kernel_waiting=false;
    uint32_t idle_sequence=0;
    uint32_t info_flags=0;
    uint32_t topology_key=0;
    bool topology_known=false;
};
extern "C" CpuLocal g_bsp_cpu;
static CpuLocal* g_cpu_registry[32]={&g_bsp_cpu};
#if SMP_SELF_TEST
__attribute__((used)) static CpuTopology g_test_cpu_topology{};
#endif
static CpuTopology cpu_topology_snapshot(){
    CpuTopology result{};uint32_t keys[32]{};result.complete=1;
    for(unsigned i=0;i<32;++i){
        auto* cpu=__atomic_load_n(&g_cpu_registry[i],__ATOMIC_ACQUIRE);
        if(!cpu)continue;
        unsigned slot=result.count++;auto& entry=result.cpus[slot];
        entry={i,UINT32_MAX,UINT32_MAX,0};
        if(!cpu->topology_known){result.complete=0;continue;}
        keys[slot]=cpu->topology_key;
        entry.core=result.core_count;entry.thread=0;
        for(unsigned j=0;j<slot;++j)if(result.cpus[j].core!=UINT32_MAX&&keys[j]==keys[slot]){
            entry.core=result.cpus[j].core;++entry.thread;
        }
        if(entry.core==result.core_count)++result.core_count;
    }
    for(unsigned i=0;i<result.count;++i)if(result.cpus[i].core!=UINT32_MAX)
        for(unsigned j=0;j<result.count;++j)if(result.cpus[i].core==result.cpus[j].core)
            result.cpus[i].siblings|=1u<<result.cpus[j].index;
    if(!result.complete)result.core_count=0;
    return result;
}
static uint64_t cpu_snapshot_clock(){
    uint32_t lo,hi;__asm__ volatile("lfence; rdtsc":"=a"(lo),"=d"(hi)::"memory");
    return ((uint64_t)hi<<32)|lo;
}
// One writer per CPU, with local interrupts excluded. Snapshotting an idle AP
// must include its current halt without waking it just to update a counter.
static void cpu_idle_begin(CpuLocal& cpu,uint64_t now){
    __atomic_fetch_add(&cpu.idle_sequence,1u,__ATOMIC_SEQ_CST);
    cpu.idle_clock.begin(now);
    __atomic_fetch_add(&cpu.idle_sequence,1u,__ATOMIC_RELEASE);
}
static uint64_t cpu_idle_end(CpuLocal& cpu){
    __atomic_fetch_add(&cpu.idle_sequence,1u,__ATOMIC_SEQ_CST);
    // Timestamp after excluding readers. Taking it before the sequence write
    // lets a remote reader extrapolate past that end and then see time regress.
    uint64_t now=cpu_snapshot_clock();
    __atomic_fetch_add(&cpu.idle_cycles,cpu.idle_clock.end(now),__ATOMIC_RELAXED);
    __atomic_fetch_add(&cpu.idle_sequence,1u,__ATOMIC_RELEASE);
    return now;
}
static CpuInfo cpu_info_snapshot(CpuLocal& cpu){
    for(;;){
        uint32_t sequence=__atomic_load_n(&cpu.idle_sequence,__ATOMIC_ACQUIRE);
        if(sequence&1){__asm__ volatile("pause");continue;}
        uint64_t idle=__atomic_load_n(&cpu.idle_cycles,__ATOMIC_RELAXED);
        uint64_t started=__atomic_load_n(&cpu.idle_clock.started,__ATOMIC_RELAXED);
        bool halted=__atomic_load_n(&cpu.idle_clock.halted,__ATOMIC_RELAXED);
        uint64_t now=cpu_snapshot_clock();
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if(sequence!=__atomic_load_n(&cpu.idle_sequence,__ATOMIC_ACQUIRE))continue;
        if(halted&&now>=started)idle+=now-started;
        return {cpu.index,cpu.info_flags,now,idle};
    }
}
static_assert(__builtin_offsetof(CpuLocal,self)==0);
static_assert(__builtin_offsetof(CpuLocal,kernel_stack_top)==8);
static_assert(__builtin_offsetof(CpuLocal,user_rsp_scratch)==16);
static_assert(__builtin_offsetof(CpuLocal,current_task)==24);
static_assert(__builtin_offsetof(CpuLocal,slice_ticks)==40);
static_assert(__builtin_offsetof(CpuLocal,idle_cycles)==48);
static_assert(__builtin_offsetof(CpuLocal,idle_clock)==56);
static_assert(__builtin_offsetof(CpuLocal,task_clock)==72);
static_assert(__builtin_offsetof(CpuLocal,started_at)==80);
static_assert(__builtin_offsetof(CpuLocal,kernel_profile_until)==88);
static_assert(__builtin_offsetof(CpuLocal,kernel_profile)==96);
static_assert(__builtin_offsetof(CpuLocal,test_nmis)==224);
static_assert(__builtin_offsetof(CpuLocal,scheduler_ready)==232);

static inline CpuLocal& cpu_local(){
    CpuLocal* local;__asm__ volatile("movq %%gs:0,%0":"=r"(local)::"memory");return *local;
}
static void init_cpu_local(CpuLocal& local,unsigned index,TSS* tss,uint64_t stack){
    local.self=&local;local.index=index;local.tss=tss;local.kernel_stack_top=stack;
    local.info_flags=index?0:CPU_INFO_COMPOSITOR;
    // Userspace cannot replace the kernel GS pointer with WRGSBASE. A future
    // TLS API must validate user bases and preserve this entry contract.
    uint64_t cr4;__asm__ volatile("mov %%cr4,%0":"=r"(cr4));cr4&=~(1ull<<16);
    __asm__ volatile("mov %0,%%cr4"::"r"(cr4):"memory");
    uint64_t base=(uint64_t)&local;
    __asm__ volatile("wrmsr"::"c"(0xc0000101u),"a"((uint32_t)base),"d"((uint32_t)(base>>32)):"memory");
    __asm__ volatile("wrmsr"::"c"(0xc0000102u),"a"(0u),"d"(0u):"memory");
}

// Source compatibility for the existing monolithic kernel. These are CPU-local
// lvalues, never aliases to the BSP's storage in C++ execution paths.
#define g_current_task (cpu_local().current_task)
#define g_current_kstack_top (cpu_local().kernel_stack_top)
#define g_user_rsp_scratch (cpu_local().user_rsp_scratch)
#define g_idle_tsc_accum (cpu_local().idle_cycles)
#define g_cpu_idle_clock (cpu_local().idle_clock)
#define g_cpu_task_clock (cpu_local().task_clock)
#define g_cpu_started_at (cpu_local().started_at)
#define g_tick_counter (cpu_local().slice_ticks)
#define g_kernel_cpu_until_tick (cpu_local().kernel_profile_until)
#define g_kernel_cpu (cpu_local().kernel_profile)
#define g_scheduler_ready (cpu_local().scheduler_ready)

#if SMP_SELF_TEST
// Exercise NMI-shaped entry while GS is still user state on both sides of a
// syscall. The opt-in test handler returns; production retains fatal NMI policy.
#define CPU_ENTRY_TEST_NMI "int $2\n"
#else
#define CPU_ENTRY_TEST_NMI ""
#endif
#endif
