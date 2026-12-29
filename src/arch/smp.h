#ifndef WYZAR_SMP_H
#define WYZAR_SMP_H

#include "gdt.h"
#include "idt.h"
#include "pagingstuff.h"
#include "../core/scheduler.h"
#include "../core/cpu_mailbox.h"

#ifndef SMP_ENABLED
#define SMP_ENABLED 0
#endif

#if SMP_ENABLED
__attribute__((used,section(".limine_requests")))
static volatile struct LIMINE_MP(request) g_smp_request={
    .id=LIMINE_SMP_REQUEST,.revision=0,.response=nullptr,.flags=0
};
#endif

static constexpr unsigned SMP_MAX_CPUS=32;
static constexpr uint64_t SMP_APIC_VA=0xFFFF8A0000000000ULL;
struct alignas(64) SmpCpu {
    uint64_t stack_top; // first field: consumed by the AP assembly trampoline
    CpuLocal local;
    uint32_t lapic_id,core_key;
    bool topology_known;
    uint32_t online;
    uint64_t interrupts,idle_entries,fault_vector,fault_rip;
    CpuMailbox mailbox;
    Task* pinned_task=nullptr;
    bool pinned_dispatch_paused=false;
    uint64_t scheduler_rsp=0;
    uint32_t timer_count=0;
    bool fine_wait=false;
    GDTTable gdt;
    TSS tss;
    alignas(16) uint8_t df_stack[32768];
    alignas(16) uint8_t nmi_stack[16384];
    alignas(16) uint8_t stack[65536];
};
static SmpCpu g_smp_cpus[SMP_MAX_CPUS];
__attribute__((used)) static uint32_t g_smp_detected_cpus=1,g_smp_online_cpus=1;
static uint32_t g_smp_bsp_lapic=0;
__attribute__((used)) static int32_t g_smp_worker_index=-1;
__attribute__((used)) static bool g_smp_worker_separate_core=false;
static bool g_smp_x2apic=false;
static volatile uint32_t* g_smp_lapic=nullptr;
static uint64_t g_smp_kernel_cr3=0,g_smp_pat=0,g_smp_tsc_hz=0;
__attribute__((used)) static uint64_t g_smp_tlb_epoch=0,g_smp_tlb_shootdowns=0;
__attribute__((used)) static uint32_t g_smp_compositor_cpu=0;
__attribute__((used)) static uint64_t g_smp_compositor_switches=0;
__attribute__((used)) static uint64_t g_smp_fine_wait_calls=0,g_smp_fine_wait_halts=0;
__attribute__((used)) static uint64_t g_smp_fine_wait_elapsed=0;
__attribute__((used)) static const uint32_t g_smp_gpu_wait_us=SMP_GPU_WAIT_US;
static constexpr uint32_t SMP_TOPOLOGY_LEAVES[]={0x1f,0xb};
static uint64_t smp_read_msr(uint32_t msr){
    uint32_t lo,hi;__asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(msr));return ((uint64_t)hi<<32)|lo;
}
static void smp_write_msr(uint32_t msr,uint64_t value){
    __asm__ volatile("wrmsr"::"c"(msr),"a"((uint32_t)value),"d"((uint32_t)(value>>32)):"memory");
}

static void smp_cpuid(uint32_t leaf,uint32_t sub,uint32_t& a,uint32_t& b,uint32_t& c,uint32_t& d){
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(leaf),"c"(sub));
}
static void smp_detect_topology(SmpCpu& cpu){
    uint32_t a,b,c,d;smp_cpuid(0,0,a,b,c,d);uint32_t max=a;
    // Limine's full APIC ID is authoritative, including on AMD systems without
    // CPUID.0B. CPUID.1's legacy eight-bit ID can truncate x2APIC destinations.
    cpu.core_key=cpu.lapic_id;cpu.topology_known=false;
    for(uint32_t leaf:SMP_TOPOLOGY_LEAVES)if(max>=leaf){
        smp_cpuid(leaf,0,a,b,c,d);
        if(b&&((c>>8)&255)==1){cpu.core_key=d>>(a&31);cpu.topology_known=true;return;}
    }
    // AMD extended topology explicitly reports threads per core.
    smp_cpuid(0x80000000,0,a,b,c,d);
    if(a>=0x8000001e){
        smp_cpuid(0x80000001,0,a,b,c,d);
        if(c&(1u<<22)){
            smp_cpuid(0x8000001e,0,a,b,c,d);unsigned threads=((b>>8)&255)+1,shift=0;
            while((1u<<shift)<threads)++shift;
            cpu.core_key=a>>shift;cpu.topology_known=true;return;
        }
    }
    if(max>=4){
        smp_cpuid(1,0,a,b,c,d);unsigned logical=(b>>16)&255;
        smp_cpuid(4,0,a,b,c,d);unsigned cores=((a>>26)&63)+1;
        if((a&31)&&logical>=cores&&logical%cores==0){
            unsigned threads=logical/cores,shift=0;while((1u<<shift)<threads)++shift;
            cpu.core_key=cpu.lapic_id>>shift;cpu.topology_known=true;
        }
    }
}
static void smp_topology(SmpCpu& cpu){
    smp_detect_topology(cpu);
    auto& local=(&cpu==&g_smp_cpus[0])?g_bsp_cpu:cpu.local;
    local.topology_key=cpu.core_key;local.topology_known=cpu.topology_known;
}
static uint32_t smp_apic_read(uint32_t reg){
    return g_smp_x2apic?(uint32_t)smp_read_msr(0x800+(reg>>4)):g_smp_lapic[reg/4];
}
static void smp_apic_write(uint32_t reg,uint32_t value){
    if(g_smp_x2apic)smp_write_msr(0x800+(reg>>4),value);else g_smp_lapic[reg/4]=value;
}
static bool smp_delivery_ready(){
    if(g_smp_x2apic)return true;
    for(unsigned tries=0;tries<100000;++tries){
        if(!(smp_apic_read(0x300)&(1u<<12)))return true;
        __asm__ volatile("pause");
    }
    return false;
}
static void smp_send_work(uint32_t destination,uint8_t vector=CPU_WORK_VECTOR){
    // x2APIC ICR WRMSR is not serializing. Publish mailbox/PTE stores before
    // notification even on that path, including write-combining destinations.
    __asm__ volatile("mfence":::"memory");
    if(g_smp_x2apic)smp_write_msr(0x830,((uint64_t)destination<<32)|vector);
    else {smp_apic_write(0x310,destination<<24);smp_apic_write(0x300,vector);}
}
static void smp_flush_local_tlb(){
    uint64_t cr3,cr4;__asm__ volatile("mov %%cr3,%0; mov %%cr4,%1":"=r"(cr3),"=r"(cr4));
    // Include global translations inherited from firmware, not only CR3-local
    // entries. Never acknowledge before the architectural invalidation finishes.
    if(cr4&(1u<<7)){uint64_t disabled=cr4&~(1ull<<7);__asm__ volatile("mov %0,%%cr4"::"r"(disabled):"memory");}
    __asm__ volatile("mov %0,%%cr3"::"r"(cr3):"memory");
    if(cr4&(1u<<7))__asm__ volatile("mov %0,%%cr4"::"r"(cr4):"memory");
}
static void smp_service_tlb(){
    auto& local=cpu_local();
    uint64_t requested=__atomic_load_n(&local.tlb_requested,__ATOMIC_ACQUIRE);
    if(requested==__atomic_load_n(&local.tlb_acknowledged,__ATOMIC_RELAXED))return;
    smp_flush_local_tlb();
    __atomic_store_n(&local.tlb_acknowledged,requested,__ATOMIC_RELEASE);
}
static bool smp_tlb_interrupt(ExceptionFrame* frame){
    if(frame->vector!=CPU_TLB_VECTOR)return false;
    scheduler_idle_interrupt();smp_service_tlb();smp_apic_write(0xb0,0);return true;
}
static void smp_kernel_wait_poll(){
    smp_service_tlb();
    unsigned owner=__atomic_load_n(&g_kernel_gate.owner,__ATOMIC_RELAXED);
    if(owner>1&&owner<=SMP_MAX_CPUS&&
       __atomic_load_n(&g_smp_cpus[owner-1].fault_vector,__ATOMIC_ACQUIRE)){
        print((char*)"[smp] Compositor CPU fault; stopping before shared-state reuse.");hcf();
    }
}
static void smp_shootdown_kernel(){
    uint64_t epoch=__atomic_add_fetch(&g_smp_tlb_epoch,1ull,__ATOMIC_RELAXED);
    unsigned self=cpu_local().index;
    uint32_t targets=0;
    for(unsigned i=0;i<SMP_MAX_CPUS;++i){
        if(i&& !__atomic_load_n(&g_smp_cpus[i].online,__ATOMIC_ACQUIRE))continue;
        targets|=1u<<i;
        auto& local=i?g_smp_cpus[i].local:g_bsp_cpu;
        __atomic_store_n(&local.tlb_requested,epoch,__ATOMIC_RELEASE);
        if(i==self){smp_service_tlb();continue;}
        if(!smp_delivery_ready()){print((char*)"[smp] TLB IPI delivery timeout.");hcf();}
        smp_send_work(i?g_smp_cpus[i].lapic_id:g_smp_bsp_lapic,CPU_TLB_VECTOR);
    }
    uint64_t started=scheduler_cycles();
    for(unsigned i=0;i<SMP_MAX_CPUS;++i){
        if(!(targets&(1u<<i)))continue;
        auto& local=i?g_smp_cpus[i].local:g_bsp_cpu;
        while(__atomic_load_n(&local.tlb_acknowledged,__ATOMIC_ACQUIRE)!=epoch){
            smp_service_tlb();
            if(scheduler_cycles()-started>g_smp_tsc_hz*2){print((char*)"[smp] TLB acknowledgement timeout; pages retained.");hcf();}
            __asm__ volatile("pause");
        }
    }
    ++g_smp_tlb_shootdowns;
}

static void smp_schedule_pinned(){
    uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    auto& cpu=g_smp_cpus[cpu_local().index];Task* task=g_current_task;
    if(task){
        scheduler_account_cpu(scheduler_cycles());
        if(task->state==TaskState::RUNNING)task->state=TaskState::READY;
        kernel_gate_switch();
        task->yielded=false;g_current_task=nullptr;
        smp_apic_write(0x320,(1u<<16)|LOCAL_TIMER_VECTOR);
        switch_context(&task->saved_rsp,cpu.scheduler_rsp,g_smp_kernel_cr3);
    }
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
}
static void smp_notify_ready(Task* task){
    if(task->pinned_cpu){
        if(!smp_delivery_ready()){print((char*)"[smp] Compositor wake IPI timeout.");hcf();}
        smp_send_work(g_smp_cpus[task->pinned_cpu].lapic_id);
    }
}
// The optional wake word belongs to a pinned-task rendezvous. Its producer
// publishes a new value before sending the existing CPU work interrupt.
static bool smp_pinned_wait(uint32_t us,CompositorSleepTrace* trace,
                            const unsigned* wake_word,unsigned expected){
    unsigned index=cpu_local().index;
    if(!index||index>=SMP_MAX_CPUS||!us||us>(wake_word?8000u:1000u)||!g_smp_tsc_hz)return false;
    auto& cpu=g_smp_cpus[index];
    uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    if(!(flags&(1u<<9))||!g_current_task||g_current_task!=cpu.pinned_task||!cpu.timer_count||
       __atomic_load_n(&g_kernel_gate.owner,__ATOMIC_RELAXED)!=index+1){
        __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");return false;
    }
    uint64_t started=scheduler_cycles(),deadline=started+(g_smp_tsc_hz*us+999999)/1000000;
    scheduler_account_cpu(started);
    cpu.fine_wait=true;
    smp_apic_write(0x320,LOCAL_TIMER_VECTOR); // one-shot; no task switch while gate is released
    kernel_gate_leave();
    uint64_t busy=0,halts=0;
    for(;;){
        uint64_t now=scheduler_cycles();if(now>=deadline)break;
        // Interrupts stay masked from this check up to STI/HLT. A wake
        // arriving in that interval is pending when the core halts.
        if(wake_word && __atomic_load_n(wake_word,__ATOMIC_ACQUIRE)!=expected)break;
        // Re-arm after early work/TLB IPIs, including an early calibration tick.
        uint64_t remaining_us=((deadline-now)*1000000+g_smp_tsc_hz-1)/g_smp_tsc_hz;
        uint64_t count=(uint64_t)cpu.timer_count*remaining_us/1000;
        smp_apic_write(0x380,count>UINT32_MAX?UINT32_MAX:count?count:1);
        // Only CPU-local clocks may change without kernel ownership. Publish
        // task CPU time and shared counters after reacquiring the gate.
        busy+=cpu.local.task_clock.charge(scheduler_cycles());cpu_idle_begin(cpu.local,scheduler_cycles());
        ++halts;
        __asm__ volatile("sti; hlt; cli":::"memory");
        scheduler_idle_interrupt();
    }
    uint64_t ready=scheduler_cycles(),ready_tick=g_tick_count;
    smp_apic_write(0x320,(1u<<16)|LOCAL_TIMER_VECTOR);
    // Keep fine_wait set while acquiring the gate: a queued timer cannot
    // schedule an AP task whose suspended GPU scope does not own the gate.
    kernel_gate_enter();cpu.fine_wait=false;
    g_current_task->cpu_cycles+=busy;
    smp_apic_write(0x320,(1u<<17)|LOCAL_TIMER_VECTOR);smp_apic_write(0x380,cpu.timer_count);
    uint64_t resumed=scheduler_cycles();
    if(trace){
        *trace={};trace->start=started;trace->deadline=ready_tick;
        trace->fine=true;trace->deadline_tsc=deadline;
        trace->ready=ready;trace->ready_tick=ready_tick;trace->ready_pid=-1;
        trace->resumed=resumed;trace->resume_tick=g_tick_count;
    }
    ++g_smp_fine_wait_calls;g_smp_fine_wait_halts+=halts;g_smp_fine_wait_elapsed+=ready-started;
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");return true;
}
static bool smp_compositor_fine_wait(uint32_t us,CompositorSleepTrace* trace){
    return smp_pinned_wait(us,trace,nullptr,0);
}
// No shared BSP state is touched from AP interrupts, faults, or NMIs.
static bool smp_dispatch(ExceptionFrame* frame){
    unsigned index=cpu_local().index;
    if(!index){
        if(g_smp_compositor_cpu&&__atomic_load_n(&g_smp_cpus[g_smp_compositor_cpu].fault_vector,__ATOMIC_ACQUIRE)){
            print((char*)"[smp] Compositor CPU fault; stopping before shared-state reuse.");hcf();
        }
        return false;
    }
    scheduler_idle_interrupt();
    SmpCpu* cpu=index<SMP_MAX_CPUS?&g_smp_cpus[index]:nullptr;
    if(frame->vector==LOCAL_TIMER_VECTOR){
        smp_apic_write(0xb0,0);
        if(cpu&&cpu->fine_wait)return true;
        if(g_current_task&&g_scheduler_ready&&
           (kernel_gate_contended()||++g_tick_counter>=SCHEDULER_TICKS)){
            g_tick_counter=0;smp_schedule_pinned();
        }
        return true;
    }
    if(frame->vector==CPU_WORK_VECTOR){
        smp_apic_write(0xb0,0);if(cpu)++cpu->interrupts;return true;
    }
    if(frame->vector==LOCAL_SPURIOUS_VECTOR || frame->vector==2)return true;
    if(cpu){cpu->fault_rip=frame->rip;__atomic_store_n(&cpu->fault_vector,frame->vector+1,__ATOMIC_RELEASE);}
    for(;;)__asm__ volatile("cli; hlt":::"memory");
}

extern "C" [[noreturn]] __attribute__((used)) void smp_ap_main(SmpCpu* processor){
    auto& cpu=*processor;
    __asm__ volatile("cli; mov %0, %%cr3"::"r"(g_smp_kernel_cr3):"memory");
    uint64_t cr0,cr4;
    __asm__ volatile("mov %%cr0,%0; mov %%cr4,%1":"=r"(cr0),"=r"(cr4));
    cr0=(cr0&~((1ull<<2)|(1ull<<3)|(1ull<<29)|(1ull<<30)))|(1ull<<1);
    cr4=(cr4| (1ull<<9)|(1ull<<10))&~((1ull<<20)|(1ull<<21));
    __asm__ volatile("mov %0,%%cr0; mov %1,%%cr4"::"r"(cr0),"r"(cr4):"memory");
    uint32_t mxcsr=0x1f80;__asm__ volatile("fninit; ldmxcsr %0"::"m"(mxcsr):"memory");
    init_cpu_gdt(cpu.gdt,cpu.tss,cpu.df_stack+sizeof(cpu.df_stack),cpu.nmi_stack+sizeof(cpu.nmi_stack));
    init_cpu_local(cpu.local,(unsigned)(&cpu-g_smp_cpus),&cpu.tss,cpu.stack_top);
    if(cpu.pinned_task)cpu.local.info_flags=CPU_INFO_COMPOSITOR;
    __asm__ volatile("lidt %0"::"m"(g_idt_ptr):"memory");
    smp_write_msr(0x277,g_smp_pat);
    smp_write_msr(0x1b,smp_read_msr(0x1b)|(1u<<11));
    // APs receive work IPIs only; all device/timer service stays on the BSP.
    smp_apic_write(0x320,1u<<16); // timer
    smp_apic_write(0x350,1u<<16); // LINT0 (no legacy PIC delivery to APs)
    smp_apic_write(0x360,1u<<16); // LINT1
    smp_apic_write(0xf0,(smp_apic_read(0xf0)&~255u)|(1u<<8)|LOCAL_SPURIOUS_VECTOR);
    smp_apic_write(0x80,0);
    smp_topology(cpu);
    // Calibrate against the BSP's verified TSC frequency. No shared HPET or
    // global tick-counter mutation is required on this CPU.
    smp_apic_write(0x3e0,3);smp_apic_write(0x380,0xffffffffu);
    uint64_t calibration=scheduler_cycles();uint32_t initial=smp_apic_read(0x390);
    while(scheduler_cycles()-calibration<g_smp_tsc_hz/100)__asm__ volatile("pause");
    uint64_t elapsed=scheduler_cycles()-calibration;uint32_t remaining=smp_apic_read(0x390);
    uint64_t per_ms=elapsed?(uint64_t)(initial-remaining)*g_smp_tsc_hz/elapsed/1000:0;
    cpu.timer_count=per_ms&&per_ms<=UINT32_MAX?(uint32_t)per_ms:0;
    smp_apic_write(0x380,0);
    cpu.local.started_at=scheduler_cycles();cpu.local.task_clock.resume(cpu.local.started_at);
    smp_flush_local_tlb();
    __atomic_store_n(&g_cpu_registry[cpu.local.index],&cpu.local,__ATOMIC_RELEASE);
    __atomic_store_n(&cpu.online,1u,__ATOMIC_RELEASE);
    for(;;){
        if(__atomic_load_n(&cpu.pinned_task,__ATOMIC_ACQUIRE)&&
           !__atomic_load_n(&cpu.pinned_dispatch_paused,__ATOMIC_ACQUIRE)){
            kernel_gate_enter();
            Task* task=cpu.pinned_task;
            if(task->state==TaskState::READY){
                kernel_gate_switch();
                g_scheduler_ready=true;g_current_task=task;
                task->state=TaskState::RUNNING;g_current_kstack_top=(uint64_t)(task->stack_base+task->stack_size);
                cpu.local.tss->rsp[0]=g_current_kstack_top;
                cpu.local.task_clock.resume(scheduler_cycles());++g_smp_compositor_switches;
                smp_apic_write(0x320,(1u<<17)|LOCAL_TIMER_VECTOR);smp_apic_write(0x380,cpu.timer_count);
                switch_context(&cpu.scheduler_rsp,task->saved_rsp,g_smp_kernel_cr3);
                kernel_gate_leave();continue;
            }
            kernel_gate_leave();
        }
        // Flush stale non-global translations at job boundaries. Jobs access
        // only permanently mapped kernel text and HHDM RAM; no unmap/page reuse
        // may happen while the BSP holds IRQs off and owns an in-flight job.
        if(__atomic_load_n(&cpu.mailbox.state,__ATOMIC_ACQUIRE)==CpuMailbox::Ready){
            __asm__ volatile("mov %0,%%cr3"::"r"(g_smp_kernel_cr3):"memory");
            cpu.mailbox.run();
        }else{
            ++cpu.idle_entries;
            uint64_t now=scheduler_cycles();cpu_idle_begin(cpu.local,now);
            // Check and halt with IF=0, then use STI's interrupt shadow to
            // avoid losing an IPI between the mailbox check and HLT.
            __asm__ volatile("sti; hlt; cli":::"memory");
            cpu_idle_end(cpu.local);
        }
    }
}
__attribute__((naked)) static void smp_ap_entry(struct LIMINE_MP(info)*){
    __asm__ volatile("cli; mov 24(%rdi),%rdi; mov (%rdi),%rsp; xor %rbp,%rbp; call smp_ap_main; ud2");
}
static_assert(__builtin_offsetof(struct LIMINE_MP(info),extra_argument)==24);
static_assert(__builtin_offsetof(SmpCpu,stack_top)==0);

// BSP only. Call with interrupts excluded and stable, owned buffers. Callbacks
// must be allocation-free, nonblocking computations on permanently mapped RAM.
static CpuMailbox* smp_start_job(void (*function)(void*),void* context){
    if(g_smp_worker_index<0||g_smp_compositor_cpu||cpu_local().index)return nullptr;
    uint64_t flags;__asm__ volatile("pushfq; popq %0":"=r"(flags));
    if(flags&(1u<<9))return nullptr; // buffer lifetime requires BSP exclusion
    auto& cpu=g_smp_cpus[g_smp_worker_index];
    if((!g_smp_x2apic&&cpu.lapic_id>255)||!smp_delivery_ready())return nullptr;
    if(__atomic_load_n(&cpu.fault_vector,__ATOMIC_ACQUIRE)||!cpu.mailbox.submit(function,context))return nullptr;
    // BSP IRQs are off; no other sender can change this CPU's ICR between the
    // readiness check and publication. Never abandon a published job.
    smp_send_work(cpu.lapic_id);
    return &cpu.mailbox;
}
static void smp_finish_job(CpuMailbox* mailbox){
    uint64_t started=scheduler_cycles();unsigned polls=0;
    while(!mailbox->done()){
        smp_service_tlb();
        if(__atomic_load_n(&g_smp_cpus[g_smp_worker_index].fault_vector,__ATOMIC_ACQUIRE)){
            print((char*)"[smp] Worker fault with an active job; stopping before buffer reuse.");hcf();
        }
        if((++polls&1023)==0&&scheduler_cycles()-started>g_smp_tsc_hz*5){
            print((char*)"[smp] Worker timeout with an active job; stopping before buffer reuse.");hcf();
        }
        __asm__ volatile("pause");
    }
    mailbox->finish();
}

static void init_smp(uint64_t tsc_frequency){
    uint32_t a,b,c,d;smp_cpuid(1,0,a,b,c,d);
    g_smp_cpus[0].lapic_id=b>>24;smp_topology(g_smp_cpus[0]);
#if SMP_ENABLED
    auto* response=g_smp_request.response;
    if(!response||!response->cpus||response->cpu_count<2||!tsc_frequency){
        print((char*)"[smp] Single-CPU fallback.");return;
    }
    g_smp_detected_cpus=response->cpu_count>UINT32_MAX?UINT32_MAX:(uint32_t)response->cpu_count;
    g_smp_bsp_lapic=response->bsp_lapic_id;g_smp_tsc_hz=tsc_frequency;
    g_smp_kernel_cr3=read_cr3();g_smp_pat=smp_read_msr(0x277);
    uint64_t base=smp_read_msr(0x1b);g_smp_x2apic=(base&(1u<<10))!=0;
    if(!g_smp_x2apic){
        uint64_t physical=base&0xffffff000ull;if(!physical)return;
        map_mmio_region(physical,SMP_APIC_VA,4096);g_smp_lapic=(volatile uint32_t*)SMP_APIC_VA;
    }
    smp_write_msr(0x1b,base|(1u<<11));
    smp_apic_write(0xf0,(smp_apic_read(0xf0)&~255u)|(1u<<8)|LOCAL_SPURIOUS_VECTOR);
    smp_apic_write(0x80,0); // BSP must receive shootdowns even when using the PIT
    g_smp_cpus[0].lapic_id=g_smp_bsp_lapic;
    smp_topology(g_smp_cpus[0]);g_secondary_interrupt_handler=smp_dispatch;
    g_tlb_interrupt_handler=smp_tlb_interrupt;g_kernel_wait_poll=smp_kernel_wait_poll;
    unsigned count=1;
    for(uint64_t i=0;i<response->cpu_count&&count<SMP_MAX_CPUS;++i){
        auto* info=response->cpus[i];if(!info||info->lapic_id==g_smp_bsp_lapic)continue;
        auto& cpu=g_smp_cpus[count++];cpu.lapic_id=info->lapic_id;
        cpu.stack_top=(uint64_t)(cpu.stack+sizeof(cpu.stack));
        info->extra_argument=(uint64_t)&cpu;
        __atomic_store_n(&info->goto_address,smp_ap_entry,__ATOMIC_RELEASE);
    }
    uint64_t started=scheduler_cycles();
    for(unsigned i=1;i<count;++i){
        auto& cpu=g_smp_cpus[i];
        while(!__atomic_load_n(&cpu.online,__ATOMIC_ACQUIRE)&&scheduler_cycles()-started<tsc_frequency/2)
            __asm__ volatile("pause");
        if(!__atomic_load_n(&cpu.online,__ATOMIC_ACQUIRE))continue;
        ++g_smp_online_cpus;
        auto score=[&](const SmpCpu& item){
            if(!item.topology_known||!g_smp_cpus[0].topology_known)return 1;
            return item.core_key!=g_smp_cpus[0].core_key?2:0;
        };
        if(g_smp_worker_index<0||score(cpu)>score(g_smp_cpus[g_smp_worker_index]))g_smp_worker_index=i;
    }
    char number[24];to_str(g_smp_online_cpus,number);
    if(g_smp_online_cpus>1)g_kernel_tlb_shootdown=smp_shootdown_kernel;
    print((char*)"[smp] Logical CPUs online:");print(number);
    if(g_smp_worker_index>=0){
        const auto& worker=g_smp_cpus[g_smp_worker_index];
        g_smp_worker_separate_core=worker.topology_known&&g_smp_cpus[0].topology_known&&
            worker.core_key!=g_smp_cpus[0].core_key;
        print((char*)"[smp] Compositor pixel worker APIC ID:");
        to_str(worker.lapic_id,number);print(number);
        if(g_smp_worker_separate_core)print((char*)"[smp] Worker uses a separate physical core.");
    }else print((char*)"[smp] AP startup timed out; rendering stays on the BSP.");
#else
    (void)tsc_frequency;print((char*)"[smp] Disabled; single-CPU fallback.");
#endif
}

// Enable only after boot/device setup, with the compositor suspended off-CPU.
// It keeps PID 1, its saved stack and deadline policy; the BSP never selects it.
static bool smp_migrate_compositor(Task* task){
    if(g_smp_worker_index<0||!task)return false;
    auto& cpu=g_smp_cpus[g_smp_worker_index];
    if(!cpu.timer_count||__atomic_load_n(&cpu.fault_vector,__ATOMIC_ACQUIRE)||
       task->state==TaskState::RUNNING||task->state==TaskState::DEAD)return false;
    uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    if(!smp_delivery_ready()){
        __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");return false;
    }
    // Boot allocations are unrelated to interactive launch latency. All boot
    // mailbox jobs are finished and the compositor is suspended at this point.
    for(auto& stats:g_cpu_stalls)stats=CpuStalls{};
    g_kernel_gate_pid=[](){return g_current_task?g_current_task->pid:UINT32_MAX;};
    kernel_gate_enable(g_smp_tsc_hz/1000);g_secondary_schedule=smp_schedule_pinned;g_task_ready_notify=smp_notify_ready;
    g_compositor_fine_wait=smp_compositor_fine_wait;
    task->pinned_cpu=g_smp_worker_index;g_smp_compositor_cpu=g_smp_worker_index;
    cpu.local.info_flags=CPU_INFO_COMPOSITOR;
    g_bsp_cpu.info_flags=0;
    __atomic_store_n(&cpu.pinned_task,task,__ATOMIC_RELEASE);
    smp_send_work(cpu.lapic_id);
    print((char*)"[smp] Compositor task migrated to CPU:");char number[24];to_str(g_smp_compositor_cpu,number);print(number);
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");return true;
}
#endif
