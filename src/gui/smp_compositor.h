#ifndef WYZAR_SMP_COMPOSITOR_H
#define WYZAR_SMP_COMPOSITOR_H
#include "../arch/smp.h"
#include "parallel_alpha.h"

__attribute__((used)) static uint64_t g_smp_compositor_jobs=0;
static uint64_t smp_alpha_render(AlphaTarget target,AlphaSurface source,VisibleRect client,VisibleRect clip){
    if(g_smp_worker_index<0||g_smp_compositor_cpu)return alpha_render(target,source,client,clip);
    // The rest of the kernel still uses BSP interrupt exclusion for surface
    // lifetime. Do not allow preemption, resize, exit or remapping while an AP
    // holds these pointers. The AP does no allocation, device I/O or scheduling.
    uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    uint64_t pixels=alpha_render_parallel(target,source,client,clip,
        [](void (*fn)(void*),void* arg){
            auto* mailbox=smp_start_job(fn,arg);if(mailbox)++g_smp_compositor_jobs;return mailbox;
        },[](CpuMailbox* mailbox){smp_finish_job(mailbox);});
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
    return pixels;
}

#if SMP_SELF_TEST
// QEMU exercises the real AP, IPI, SSE and compositor dispatch path. This is
// deliberately opt-in; it is not a boot-time benchmark or hardware claim.
__attribute__((used)) static bool g_smp_render_test_passed=false;
static void smp_compositor_self_test(){
    constexpr int width=384,height=256,pitch=width+8;
    auto* source=(uint32_t*)kmalloc(width*height*4);
    auto* actual=(uint32_t*)kmalloc(pitch*height*4);
    auto* expected=(uint32_t*)kmalloc(pitch*height*4);
    if(!source||!actual||!expected){print((char*)"[smp-test] Allocation failed.");hcf();}
    for(unsigned pass=0;pass<48;++pass){
        for(int i=0;i<width*height;++i)source[i]=(uint32_t)i*1664525u+pass*1013904223u;
        for(int i=0;i<pitch*height;++i)actual[i]=expected[i]=0xff102030u+(uint32_t)i;
        VisibleRect client={-(int)(pass%9),-(int)(pass%7),width+(int)(pass%5),height+(int)(pass%3)};
        VisibleRect clip={0,0,width,height};
        AlphaSurface input{source,width,height,width*4};
        uint64_t serial=alpha_render({expected,width,height,pitch*4},input,client,clip);
        uint64_t parallel=smp_alpha_render({actual,width,height,pitch*4},input,client,clip);
        if(serial!=parallel){print((char*)"[smp-test] Pixel count mismatch.");hcf();}
        for(int i=0;i<pitch*height;++i)if(actual[i]!=expected[i]){
            print((char*)"[smp-test] Pixel or row padding mismatch.");hcf();
        }
    }
    kfree(expected);kfree(actual);kfree(source);
    g_smp_render_test_passed=true;
    print(g_smp_worker_index>=0?(char*)"[smp-test] AP compositor equivalence passed (48 jobs).":
                                (char*)"[smp-test] Single-CPU compositor equivalence passed.");
}
#endif
#endif
