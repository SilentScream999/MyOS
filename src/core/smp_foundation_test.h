#ifndef WYZAR_SMP_FOUNDATION_TEST_H
#define WYZAR_SMP_FOUNDATION_TEST_H
#if SMP_SELF_TEST
__attribute__((used)) static bool g_smp_foundation_test_passed=false;
__attribute__((used)) static bool g_smp_tlb_test_passed=false;
struct SmpTlbProbe {volatile uint64_t* alias;uint64_t before=0,after=0;uint32_t ready=0,go=0;};
static void smp_tlb_probe(void* argument){
    auto& probe=*(SmpTlbProbe*)argument;probe.before=*probe.alias;
    __atomic_store_n(&probe.ready,1u,__ATOMIC_RELEASE);
    while(!__atomic_load_n(&probe.go,__ATOMIC_ACQUIRE)){smp_service_tlb();__asm__ volatile("pause");}
    probe.after=*probe.alias;
}
struct SmpTlbRemap {uint64_t alias,physical;};
static void smp_tlb_remap(void* argument){
    auto& request=*(SmpTlbRemap*)argument;
    map_page(request.alias,request.physical,PRESENT|WRITABLE|NX);
}
static void smp_tlb_self_test(){
    if(g_smp_worker_index<0){g_smp_tlb_test_passed=true;return;}
    uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    uint64_t a=alloc_phys_page(),b=alloc_phys_page();
    *(uint64_t*)(HHDM+a)=0x12345678;*(uint64_t*)(HHDM+b)=0x87654321;
    constexpr uint64_t alias=0xffff8b0000000000ull;
    map_page(alias,a,PRESENT|WRITABLE|NX);
    SmpTlbProbe probe{(volatile uint64_t*)alias};
    auto* mailbox=smp_start_job(smp_tlb_probe,&probe);
    if(!mailbox){print((char*)"[smp-test] TLB worker unavailable.");hcf();}
    uint64_t started=scheduler_cycles();
    while(!__atomic_load_n(&probe.ready,__ATOMIC_ACQUIRE)){
        if(scheduler_cycles()-started>g_smp_tsc_hz){print((char*)"[smp-test] TLB probe startup timeout.");hcf();}
        __asm__ volatile("pause");
    }
    // AP cached A with IF=0. Its polling acknowledgement must invalidate that
    // translation before this remap returns, even though the IPI is masked.
    map_page(alias,b,PRESENT|WRITABLE|NX);
    __atomic_store_n(&probe.go,1u,__ATOMIC_RELEASE);smp_finish_job(mailbox);
    if(probe.before!=0x12345678||probe.after!=0x87654321){print((char*)"[smp-test] Stale remote TLB translation.");hcf();}
    // Reverse direction: cache A on the BSP, then let the AP change the PTE.
    // smp_finish_job must service the BSP's request with its own IF still zero.
    map_page(alias,a,PRESENT|WRITABLE|NX);
    if(*(volatile uint64_t*)alias!=0x12345678){print((char*)"[smp-test] BSP TLB probe failed.");hcf();}
    SmpTlbRemap reverse{alias,b};mailbox=smp_start_job(smp_tlb_remap,&reverse);
    if(!mailbox){print((char*)"[smp-test] Reverse TLB worker unavailable.");hcf();}
    smp_finish_job(mailbox);
    if(*(volatile uint64_t*)alias!=0x87654321){print((char*)"[smp-test] Stale BSP TLB translation.");hcf();}
    unmap_page(alias);free_phys_page(a);free_phys_page(b);
    g_smp_tlb_test_passed=true;
    print((char*)"[smp-test] Remote TLB remap/unmap acknowledgement passed with IF=0.");
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
}
struct SmpAllocatorTest {uint32_t seed;bool passed=false;unsigned cpu=0;};
static void smp_allocator_test_job(void* argument){
    auto& test=*(SmpAllocatorTest*)argument;
    auto& local=cpu_local();test.cpu=local.index;
    uint64_t original_scratch=local.user_rsp_scratch;
    local.user_rsp_scratch=0xcafe0000u+test.seed;
    for(unsigned pass=0;pass<256;++pass){
        unsigned size=1+(pass*97+test.seed)%8192;
        uint8_t pattern=(uint8_t)(pass+test.seed);
        auto* bytes=(uint8_t*)kmalloc(size);
        if(!bytes)return;
        memset(bytes,pattern,size);
        auto* grown=(uint8_t*)krealloc(bytes,size+1073);
        if(!grown){kfree(bytes);return;}
        for(unsigned i=0;i<size;++i)if(grown[i]!=pattern){kfree(grown);return;}
        kfree(grown);
        uint64_t page=alloc_phys_page();auto* data=(uint8_t*)(HHDM+page);
        for(unsigned i=0;i<4096;++i)if(data[i]){free_phys_page(page);return;}
        memset(data,pattern,4096);free_phys_page(page);
        if(&cpu_local()!=&local||local.self!=&local||local.user_rsp_scratch!=0xcafe0000u+test.seed)return;
    }
    local.user_rsp_scratch=original_scratch;test.passed=true;
}
static void smp_foundation_self_test(){
    uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    auto& bsp=cpu_local();Task* original_task=bsp.current_task;
    SmpAllocatorTest remote{123},local{456};
    CpuMailbox* mailbox=smp_start_job(smp_allocator_test_job,&remote);
    smp_allocator_test_job(&local);
    if(mailbox)smp_finish_job(mailbox);
    bool passed=local.passed&&local.cpu==0&&bsp.current_task==original_task&&
        bsp.self==&bsp&&(!mailbox||(remote.passed&&remote.cpu>0&&remote.cpu!=local.cpu));
    if(!passed){print((char*)"[smp-test] CPU-local/allocator test failed.");hcf();}
    g_smp_foundation_test_passed=true;
    print(mailbox?(char*)"[smp-test] CPU-local isolation and concurrent AP/BSP allocation passed.":
                  (char*)"[smp-test] CPU-local and allocator single-CPU fallback passed.");
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
}
#endif
#endif
