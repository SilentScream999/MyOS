#ifndef WYZAR_STALL_METRICS_H
#define WYZAR_STALL_METRICS_H
#include <stdint.h>
// Raw TSC ticks; divide by tsc_hz for seconds. Each entry has one CPU writer.
struct StallSample {
    uint64_t count=0,total=0,maximum=0;
    void add(uint64_t ticks){++count;total+=ticks;if(ticks>maximum)maximum=ticks;}
};
static inline uint64_t stall_clock(){
    uint32_t lo,hi;
    __asm__ volatile("lfence; rdtsc":"=a"(lo),"=d"(hi)::"memory");
    return ((uint64_t)hi<<32)|lo;
}
struct CpuStalls { StallSample gate_wait,gate_hold,heap_hold;uint64_t gate_started=0; };
static_assert(sizeof(CpuStalls)==80,"QEMU stall counter layout");
static CpuStalls g_cpu_stalls[32];
static StallSample g_frame_intervals;
enum KernelStallKind : uint32_t { STALL_GATE_WAIT,STALL_GATE_HOLD,STALL_SYSCALL };
struct KernelStallEvent {
    uint64_t serial=0,begin=0,end=0,detail=0;
    uint32_t cpu=0,kind=0,pid=0,reserved=0;
    uint64_t interrupted_rip=0;
};
static KernelStallEvent g_kernel_stalls[128];
static uint64_t g_kernel_stall_serial=0,g_kernel_stall_threshold=0;
// Writers own the kernel gate and exclude IRQ handoff. No logging,
// allocations, or symbol lookup here.
static void kernel_stall_record(KernelStallKind kind,uint32_t cpu,uint32_t pid,
                                uint64_t detail,uint64_t begin,uint64_t end,uint64_t interrupted_rip=0){
    if(!g_kernel_stall_threshold||end<begin||end-begin<g_kernel_stall_threshold)return;
    uint64_t serial=++g_kernel_stall_serial;
    g_kernel_stalls[serial%128]={serial,begin,end,detail,cpu,(uint32_t)kind,pid,0,interrupted_rip};
}
#endif
