#pragma once

namespace nvidia::dispatch {
// The launch task owns firmware and all allocations. Delegate only the
// presentation loop, retaining the parent stack until the child returns.
static Task* presenter;
static unsigned processor;
static bool returned;
// Only the dedicated presenter arms this word. A one-shot timer bounds
// the delay even if the APIC is busy, the producer stalls, or F10 arrives.
static unsigned waiter,signals,timeouts;
static void notify_frame() {
    if (!__atomic_load_n(&waiter,__ATOMIC_ACQUIRE)) return;
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    const auto target=__atomic_exchange_n(&waiter,0u,__ATOMIC_ACQ_REL);
    if (target && target==processor && target<SMP_MAX_CPUS &&
        (g_smp_x2apic || !(smp_apic_read(0x300)&(1u<<12))))
        smp_send_work(g_smp_cpus[target].lapic_id);
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
}
static bool wait_for_frame(bool probe=false,unsigned us=1000) {
    if (!processor || cpu_local().index!=processor) return false;
    __atomic_store_n(&waiter,processor,__ATOMIC_RELEASE);
    if (!probe && trace::display_state()!=trace::live) {
        __atomic_store_n(&waiter,0u,__ATOMIC_RELEASE);
        return true;
    }
    const bool waited=smp_pinned_wait(us,nullptr,&waiter,processor);
    const unsigned pending=__atomic_exchange_n(&waiter,0u,__ATOMIC_ACQ_REL);
    if (!pending) ++signals;
    else if (waited) ++timeouts;
    return waited;
}
static void* context;
static void (*invoke)(void*);
static void entry() {
    __asm__ volatile("sti" ::: "memory");
    if (invoke) invoke(context);
    __atomic_store_n(&returned,true,__ATOMIC_RELEASE);
    task_exit();
}
static void prepare() {
    if (!g_smp_compositor_cpu || !g_smp_worker_separate_core) return;
    for (unsigned i=1;i<SMP_MAX_CPUS;++i) {
        auto& c=g_smp_cpus[i];
        if (!__atomic_load_n(&c.online,__ATOMIC_ACQUIRE) || !c.timer_count ||
            !c.topology_known || c.core_key==g_smp_cpus[0].core_key ||
            c.core_key==g_smp_cpus[g_smp_compositor_cpu].core_key ||
            c.pinned_task || c.fault_vector || (!g_smp_x2apic && c.lapic_id>255)) continue;
        processor=i;
        presenter=task_create(entry,16,"RTX 5080 presentation");
        return;
    }
}
static void cancel_unused() {
    if (presenter) { scheduler_add_task(presenter); presenter=nullptr; }
}
template<class Work>
static void run(Work& work) {
    if (!presenter) { work(); return; }
    auto& cpu=g_smp_cpus[processor];
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    if (cpu.pinned_task || cpu.fault_vector || !smp_delivery_ready()) {
        __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
        work();
        return;
    }
    context=&work;
    invoke=[](void* ptr){ (*static_cast<Work*>(ptr))(); };
    auto* task=presenter;
    presenter=nullptr;
    task->pinned_cpu=processor;
    scheduler_add_task(task);
    __atomic_store_n(&cpu.pinned_task,task,__ATOMIC_RELEASE);
    smp_send_work(cpu.lapic_id);
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
    while (!__atomic_load_n(&returned,__ATOMIC_ACQUIRE)) {
        if (__atomic_load_n(&cpu.fault_vector,__ATOMIC_ACQUIRE)) hcf();
        task_sleep_ms(4);
    }
    // The AP's pinned task remains allocated through its final context switch.
    invoke=nullptr;
    context=nullptr;
}
// A pinned AP can release kernel ownership while copying immutable host
// pixels into its private PRAMIN window. Keep timer scheduling suppressed
// as in smp_compositor_fine_wait, but continue servicing TLB IPIs.
// No allocation, logging, sleep, mapping changes or shared kernel calls
// are allowed inside this scope.
struct UploadScope {
    SmpCpu* cpu=nullptr;
    UploadScope() {
        const unsigned i=cpu_local().index;
        if (!i || i!=processor || i>=SMP_MAX_CPUS) return;
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
        if ((flags&(1u<<9)) && g_smp_cpus[i].pinned_task==g_current_task &&
            __atomic_load_n(&g_kernel_gate.owner,__ATOMIC_RELAXED)==i+1) {
            cpu=&g_smp_cpus[i];
            cpu->fine_wait=true;
            kernel_gate_leave();
        }
        __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
    }
    ~UploadScope() {
        if (!cpu) return;
        __asm__ volatile("cli" ::: "memory");
        kernel_gate_enter();
        cpu->fine_wait=false;
        __asm__ volatile("sti" ::: "memory");
    }
};
struct Load {
    CpuInfo before[SMP_MAX_CPUS]{};
    void sample(bool final) {
        for (unsigned i=0;i<SMP_MAX_CPUS;++i) {
            auto* local=__atomic_load_n(&g_cpu_registry[i],__ATOMIC_ACQUIRE);
            if (!local) continue;
            const auto now=cpu_info_snapshot(*local);
            if (!final) { before[i]=now; continue; }
            if (now.sampled_at<=before[i].sampled_at || now.idle_cycles<before[i].idle_cycles) continue;
            const auto elapsed=now.sampled_at-before[i].sampled_at;
            const auto idle=now.idle_cycles-before[i].idle_cycles;
            const unsigned busy=idle>=elapsed ? 0 : 1000-(idle*1000/elapsed);
            // High 32 bits identify the logical processor.
            trace::value("8D CPU index / busy per mille:",(uint64_t(i)<<32)|busy);
        }
    }
};
}
