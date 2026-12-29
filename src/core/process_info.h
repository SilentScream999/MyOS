#ifndef WYZAR_PROCESS_INFO_H
#define WYZAR_PROCESS_INFO_H
#include <stdint.h>

// SYS_GPU_INFO. Engine times are cumulative microseconds measured by GPU
// command timestamps while a Task Manager sampling lease is active.
struct GpuInfo {
    uint64_t tick_ms,render_us,blit_us,invalid_frames;
    uint32_t device,accelerated,timing_valid,clock_valid,requested_mhz,actual_mhz;
    uint32_t draw_requested_mhz,draw_actual_mhz;
    uint64_t draw_tick_ms;
};

// Optional SYS_GPU_INFO extension. Legacy applications still receive GpuInfo.
// On GB203 the two timelines measure submit-to-fence time, including waits.
struct GpuDisplay {
    uint32_t video_mib, refresh_millihz, fps_tenths, flips;
};
struct GpuSnapshot {
    GpuInfo info;
    GpuDisplay display;
};
constexpr uint32_t GPU_RTX5080=0x2c02;

// SYS_PROCESS_INFO (218): one coherent snapshot, at most capacity records.
// Returns total record count so callers can indicate truncation. TSC cycles
// include syscall/interrupt work on the task; halted time is excluded.
struct ProcessInfo {
    uint32_t pid, state;
    uint64_t cpu_cycles;
    char name[256];
};
struct ProcessTotals {
    uint64_t elapsed_cycles, idle_cycles;
};
enum ProcessKind : uint32_t { PROCESS_PROGRAM,PROCESS_BACKGROUND,PROCESS_KERNEL,PROCESS_KIND_COUNT };
// Optional fourth SYS_PROCESS_INFO argument (ABI 10). Existing record/totals
// layouts stay unchanged. Kinds follow snapshot order; tick_ms timestamps it.
struct ProcessMetadata {
    uint64_t tick_ms;
    uint32_t kinds[256];
};
// ABI 14: set this capacity flag to request the fifth argument. Without the
// flag, ignore R8: older callers need not initialize unused syscall registers.
static constexpr uint64_t PROCESS_INFO_WITH_PLACEMENT=1ull<<32;
struct ProcessPlacement { uint32_t cpu[256]; };
enum CpuInfoFlags : uint32_t { CPU_INFO_COMPOSITOR=1 };
struct CpuInfo {
    uint32_t index,flags;
    uint64_t sampled_at,idle_cycles;
};
// SYS_CPU_INFO (226): online logical processors, including an active halt.
// Percentages use each record's timestamp; 100% means one logical processor.
struct CpuSnapshot {
    uint32_t count,reserved;
    uint64_t tick_ms;
    CpuInfo cpus[32];
};
// ABI 15, SYS_CPU_TOPOLOGY (227). Core/thread numbers describe online CPUs.
// A zero complete flag means some CPUID topology is unavailable; unknown
// entries use UINT32_MAX, never an invented one-core-per-logical-CPU mapping.
struct CpuTopologyInfo { uint32_t index,core,thread,siblings; };
struct CpuTopology {
    uint32_t count,core_count,complete,reserved;
    CpuTopologyInfo cpus[32];
};
enum KernelCpuPhase : uint32_t {
    KCPU_OTHER, KCPU_USB_EVENTS, KCPU_HUBS, KCPU_ROOT_PORTS,
    KCPU_KEY_REPEAT, KCPU_INTERRUPTS, KCPU_SCHEDULER, KCPU_COUNT
};
// SYS_KERNEL_CPU (219): opt-in PID 0 profiling. Reading renews a two-second
// lease. No further reads automatically turn profiling off.
struct KernelCpuInfo {
    uint64_t sampled_at;
    uint64_t tick;
    uint64_t cycles[KCPU_COUNT];
    uint64_t calls[KCPU_COUNT];
};
#endif
