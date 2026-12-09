#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#define helpers_h
#define PMM_HOST_TEST
#define HEAP_HOST_TEST
#define HEAP_HOST_GUARD
static void print(char*){}
static void to_hex(uint64_t,char*){}
static void to_str(uint64_t,char*){}
static uint64_t read_cr3(){return 0;}
[[noreturn]] static void hcf(){abort();}
static std::mutex pmm_lock,heap_lock;
struct PmmGuard {std::lock_guard<std::mutex> guard{pmm_lock};};
struct heap_guard {std::lock_guard<std::mutex> guard{heap_lock};};
#include "src/core/heap.h"
alignas(4096) static uint8_t memory[128*1024*1024];
static void verify(uint8_t* p,size_t bytes,uint8_t value){
    for(size_t i=0;i<bytes;++i)assert(p[i]==value);
}
int main(){
    HHDM=(uint64_t)memory;
    pmm_regions[0]={PAGE_SIZE,sizeof(memory)};pmm_region_count=1;
    total_usable_ram=sizeof(memory)-PAGE_SIZE;
    init_heap();
    auto* live=(uint8_t*)kmalloc(8294416);memset(live,0x39,8294416);
    auto* boot=(uint8_t*)kmalloc(60*1024*1024+123);memset(boot,0xa5,60*1024*1024+123);
    auto* neighbor=(uint8_t*)kmalloc(113);memset(neighbor,0x71,113);
    kfree(boot);
    uint64_t used=g_heap_bytes_used,free=get_free_ram_count();
    uint64_t reclaimed=heap_reclaim_boot();
    assert(reclaimed>=55*1024*1024);
    assert(get_free_ram_count()==free+reclaimed&&g_heap_bytes_used==used);
    verify(live,8294416,0x39);verify(neighbor,113,0x71);
    // Returned extents are usable for contiguous allocations, not just pages.
    uint64_t bump=pmm_regions[0].bump;
    uint64_t frame=alloc_phys_pages(2048);
    assert(pmm_regions[0].bump==bump);
    verify(memory+frame,2048*PAGE_SIZE,0);
    memset(memory+frame,0x65,2048*PAGE_SIZE);
    free_phys_pages(frame,2048);
    uint64_t page=alloc_phys_page();verify(memory+page,PAGE_SIZE,0);
    free_phys_page(page);
    // Exercise the split heap headers on both sides of returned pages.
    auto* next=(uint8_t*)kmalloc(30*1024*1024);memset(next,0x82,30*1024*1024);
    verify(live,8294416,0x39);verify(neighbor,113,0x71);
    kfree(next);kfree(neighbor);kfree(live);
    assert(g_heap_bytes_used==0);
    uint64_t available=0;
    for(auto* b=g_heap_head;b;b=b->next){
        heap_check(b,"test");
        if(b->next)assert(b->next->prev==b);
        if(b->free)available+=b->size-sizeof(HeapBlock);
    }
    assert(available>=4*1024*1024);
    puts("PASS: boot heap reclaim preserves live neighbors, accounting, headers and contiguous reuse");
}
