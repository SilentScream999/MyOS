#include <cassert>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
#define helpers_h
#define PMM_HOST_TEST
#include "src/core/spinlock.h"
static void print(char*) {}
static void to_hex(uint64_t,char*) {}
static void to_str(uint64_t,char*) {}
static uint64_t read_cr3() { return 0; }
[[noreturn]] static void hcf() { std::abort(); }
// Exercise the kernel's actual lock, with unique simulated CPU owner IDs.
static RecursiveSpinLock allocator_lock;
static std::atomic<uint32_t> next_cpu{1};
static thread_local uint32_t host_cpu=next_cpu.fetch_add(1);
struct PmmGuard {
    PmmGuard(){allocator_lock.lock(host_cpu);}
    ~PmmGuard(){allocator_lock.unlock();}
};
#include "src/arch/pagingstuff.h"
alignas(4096) static uint8_t memory[64*1024*1024];
static std::atomic<bool> owned[sizeof(memory)/4096];

static void extent_regressions(){
    auto reset=[](){pmm_free_head=nullptr;pmm_free_extents=nullptr;pmm_free_count=0;pmm_cur_region=0;};
    reset();pmm_region_count=2;
    pmm_regions[0]={PAGE_SIZE,5*PAGE_SIZE};pmm_regions[1]={6*PAGE_SIZE,20*PAGE_SIZE};
    auto large=alloc_phys_pages(6);assert(large==6*PAGE_SIZE);
    assert(pmm_free_count==4&&"a short region tail was lost during contiguous allocation");
    auto tail=alloc_phys_pages(4);assert(tail==PAGE_SIZE);
    free_phys_pages(large,6);free_phys_pages(tail,4);
    assert(pmm_free_count==10); // the one-page hole must not be bridged
    reset();pmm_region_count=1;pmm_regions[0]={PAGE_SIZE,sizeof(memory)};
    large=alloc_phys_pages(64);auto bump=pmm_regions[0].bump;
    free_phys_pages(large+16*PAGE_SIZE,16);free_phys_pages(large+48*PAGE_SIZE,16);
    free_phys_pages(large+32*PAGE_SIZE,16);free_phys_pages(large,16);
    assert(alloc_phys_pages(64)==large&&pmm_regions[0].bump==bump&&pmm_free_count==0);
    free_phys_pages(large,64);
    // Native windows start small, expand to display backing, then retire both
    // spans. Repeated split/return must not keep consuming fresh bump RAM.
    auto previous=alloc_phys_pages(2048);free_phys_pages(previous,2048);
    auto small=alloc_phys_pages(384);large=alloc_phys_pages(2048);
    free_phys_pages(small,384);free_phys_pages(large,2048);bump=pmm_regions[0].bump;
    for(unsigned cycle=0;cycle<128;++cycle){
        small=alloc_phys_pages(384);large=alloc_phys_pages(2048);
        free_phys_pages(small,384);free_phys_pages(large,2048);
        assert(pmm_regions[0].bump==bump&&"resize/close fragmented reusable contiguous RAM");
    }
    reset();
    puts("Physical spans: region-tail accounting, both-neighbor coalescing, holes and 128 small/expand/close cycles passed.");
}

int main() {
    HHDM=(uintptr_t)memory;
    extent_regressions();
    pmm_regions[0]={PAGE_SIZE,sizeof(memory)/2};
    pmm_regions[1]={sizeof(memory)/2+PAGE_SIZE,sizeof(memory)};
    pmm_region_count=2;
    // Preserve a hole when advancing between regions.
    memset(memory+sizeof(memory)/2,0xa5,PAGE_SIZE);
    // Seed the same contiguous-return path used by boot heap trimming. Both
    // single-page and multi-page callers must share it without double owners.
    auto recycled=alloc_phys_pages(2048);
    memset(memory+recycled,0x63,2048*PAGE_SIZE);
    free_phys_pages(recycled,2048);
    auto extent_bump=pmm_regions[0].bump;
    for(unsigned cycle=0;cycle<8;++cycle){
        auto reused=alloc_phys_pages(2048);assert(reused==recycled);
        for(unsigned i=0;i<2048*PAGE_SIZE;++i)assert(memory[reused+i]==0);
        memset(memory+reused,0x63,2048*PAGE_SIZE);free_phys_pages(reused,2048);
        assert(pmm_regions[0].bump==extent_bump);
    }
    std::vector<std::thread> workers;
    for(unsigned worker=0;worker<8;++worker)workers.emplace_back([worker]{
        for(unsigned step=0;step<1024;++step){
            unsigned count=(step+worker)%3+1;
            uint64_t physical=alloc_phys_pages(count);
            for(unsigned p=0;p<count;++p){
                unsigned index=physical/PAGE_SIZE+p;
                assert(!owned[index].exchange(true)&&"page allocated to two callers");
                auto* bytes=memory+index*PAGE_SIZE;
                for(unsigned i=0;i<PAGE_SIZE;++i)assert(bytes[i]==0);
                memset(bytes,0x37,PAGE_SIZE);
            }
            std::this_thread::yield();
            for(unsigned p=0;p<count;++p){
                unsigned index=physical/PAGE_SIZE+p;
                for(unsigned i=0;i<PAGE_SIZE;++i)assert(memory[index*PAGE_SIZE+i]==0x37);
                assert(owned[index].exchange(false));
                free_phys_page(index*PAGE_SIZE);
            }
        }
    });
    for(auto& worker:workers)worker.join();
    for(unsigned i=0;i<PAGE_SIZE;++i)assert(memory[sizeof(memory)/2+i]==0xa5);
    for(auto& page:owned)assert(!page);
    // One-page API must also zero recycled pages and advance a full region.
    uint64_t one=alloc_phys_page();
    for(unsigned i=0;i<PAGE_SIZE;++i)assert(memory[one+i]==0);
    free_phys_page(one);
    puts("Physical page allocation: concurrent unique ownership, recycling, zeroing and region gaps passed.");
}
