#ifndef paging_h
#define paging_h

// ── pagingstuff.h ─────────────────────────────────────────────────────────────
//
// Phase 2 — Memory Management
//
// PMM  (Physical Memory Manager)
//   • Parses ALL usable Limine memory map entries (not just the largest).
//   • Bump-allocates across regions in order; when a region is exhausted it
//     advances to the next one automatically.
//   • free_phys_page() returns pages to a LIFO freelist embedded in the freed
//     pages themselves (accessed via HHDM) — zero extra memory required.
//   • alloc_phys_page() drains the freelist before touching the bump pointer.
//
// VMM  (Virtual Memory Manager)
//   • 4-level page tables (PML4 → PDPT → PD → PT).
//   • map_page()   — map one 4 KiB page with arbitrary flags.
//   • unmap_page() — clear a PTE and flush the TLB entry.
//   • map_2m() / map_range_huge() — 2 MiB huge-page fast path for HHDM setup.
//   • map_ecam_region() / map_mmio_region() — MMIO helpers (cache-disabled).
//   • map_hhdm_usable() — maps usable RAM regions via the HHDM offset.
//
// User / kernel address space separation
//   • USERSPACE_END   — top of the canonical user address range.
//   • KERNELSPACE_BASE — bottom of the canonical kernel address range.
//   • is_user_address() / is_kernel_address() — quick range checks.
//   • create_user_page_table() — allocate a new PML4 that shares the kernel
//     half (top 256 entries) with the current address space but has a clean
//     user half (bottom 256 entries).  Returns the physical address of the
//     new PML4 so it can be stored in a PCB and loaded with switch_to_cr3().
//   • switch_to_cr3() — write CR3, flushing the entire TLB.
//
// ─────────────────────────────────────────────────────────────────────────────

#include "structures.h"
#include "helpers.h"
#include <stdint.h>
#include "user_address_space.h"

extern "C" {
    #include "limine.h"
}

// ── Limine requests ───────────────────────────────────────────────────────────

__attribute__((used, section(".limine_requests")))
static volatile struct limine_rsdp_request rsdp_req = {
    .id = LIMINE_RSDP_REQUEST,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_req = {
    .id = LIMINE_MEMMAP_REQUEST,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_req = {
    .id = LIMINE_HHDM_REQUEST,
    .revision = 0
};

// ── Global constants / state ──────────────────────────────────────────────────

static uint64_t HHDM = 0;           // set by kmain before any alloc call
#define PAGE_SIZE 0x1000ULL

// ── Address space layout ──────────────────────────────────────────────────────
//
// x86-64 canonical address space (48-bit VA, 4-level paging):
//
//   0x0000_0000_0000_0000 – 0x0000_7FFF_FFFF_FFFF   user space   (128 TiB)
//   0xFFFF_8000_0000_0000 – 0xFFFF_FFFF_FFFF_FFFF   kernel space (128 TiB)
//
// The PML4 index boundary between the two halves is entry 256:
//   indices 0–255   → user half  (bit 47 = 0)
//   indices 256–511 → kernel half (bit 47 = 1, sign-extended)

static constexpr uint64_t USERSPACE_END    = 0x0000'8000'0000'0000ULL;
static constexpr uint64_t KERNELSPACE_BASE = 0xFFFF'8000'0000'0000ULL;

static inline bool is_user_address  (uint64_t va) { return va <  USERSPACE_END;    }
static inline bool is_kernel_address(uint64_t va) { return va >= KERNELSPACE_BASE; }

// ── PMM: physical page freelist ───────────────────────────────────────────────
// Freed pages are stored in a singly-linked list.  The first 8 bytes of each
// freed page (accessed via HHDM) hold the "next" pointer.  No external memory
// is required.

struct PhysFreeNode {
    PhysFreeNode* next;
};

static PhysFreeNode* pmm_free_head  = nullptr;
static uint64_t      pmm_free_count = 0;

// Reclaimed heap spans retain their contiguous shape. Keeping these separate
// from single-page returns avoids making later heap growth exhaust bump RAM
// while reusable contiguous memory sits in the page freelist.
struct PhysFreeExtent { PhysFreeExtent* next; uint64_t pages; };
static PhysFreeExtent* pmm_free_extents;

// Caller holds PmmGuard. Keep spans ordered and merge both physical neighbors;
// a small window carved out of a display-sized span must rejoin it on return.
static void pmm_return_extent(uint64_t phys,uint64_t count){
    if(!count)return;
    PhysFreeExtent* previous=nullptr;auto** link=&pmm_free_extents;
    while(*link&&(uint64_t)*link-HHDM<phys){previous=*link;link=&(*link)->next;}
    auto* next=*link;
    if(previous&&(uint64_t)previous-HHDM+previous->pages*PAGE_SIZE==phys){
        previous->pages+=count;
        if(next&&phys+count*PAGE_SIZE==(uint64_t)next-HHDM){
            previous->pages+=next->pages;previous->next=next->next;
        }
    }else{
        auto* extent=(PhysFreeExtent*)(HHDM+phys);
        extent->pages=count;extent->next=next;*link=extent;
        if(next&&phys+count*PAGE_SIZE==(uint64_t)next-HHDM){
            extent->pages+=next->pages;extent->next=next->next;
        }
    }
    pmm_free_count+=count;
}

// Caller holds PmmGuard. Allocate from the end so the extent header stays put.
static uint64_t pmm_take_extent(uint64_t count) {
    for(auto** link=&pmm_free_extents;*link;link=&(*link)->next){
        auto* extent=*link;
        if(extent->pages<count)continue;
        extent->pages-=count;
        uint64_t phys=(uint64_t)extent-HHDM+extent->pages*PAGE_SIZE;
        if(!extent->pages)*link=extent->next;
        pmm_free_count-=count;
        return phys;
    }
    return 0;
}

// ── PMM: multi-region bump allocator ──────────────────────────────────────────
// We track every usable memory region from the Limine map and allocate from
// them in address order.  When the current region is exhausted, we advance to
// the next one.  This avoids leaving large regions unused (the old code only
// used the single largest region).

#define PMM_MAX_REGIONS 64

struct PMMRegion {
    uint64_t bump;   // next free physical address in this region
    uint64_t end;    // one-past-end physical address of this region
};

static PMMRegion pmm_regions[PMM_MAX_REGIONS];
static int       pmm_region_count   = 0;
static int       pmm_cur_region     = 0;

// Highest address in the firmware map, for diagnostics only. Reserved/MMIO
// ranges can be far above RAM and need not end on a page boundary.
static uint64_t max_hhdm_size      = 0;
static uint64_t total_usable_ram   = 0;

// Syscalls and GPU mapping allocate pages with interrupts enabled. Reserve an
// extent atomically across CPUs and against local preemption, including when
// the heap grows in another task. Zeroing the reserved memory stays preemptible.
#ifndef PMM_HOST_TEST
#include "../core/irq_spinlock.h"
#include "../core/kernel_gate.h"
static RecursiveSpinLock g_pmm_lock;
struct PmmGuard:IrqSpinGuard {
    PmmGuard():IrqSpinGuard(g_pmm_lock){}
};
#endif

// ── init_physical_allocator ───────────────────────────────────────────────────
// Parse the Limine memory map.  Register every USABLE region with the bump
// allocator and compute max_hhdm_size.
// Call once, before HHDM is needed for anything except the HHDM offset itself.

void init_physical_allocator() {
    auto* memmap = memmap_req.response;
    char str[64];

    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        auto* entry = memmap->entries[i];

        uint64_t top = entry->base + entry->length;
        if (top > max_hhdm_size) max_hhdm_size = top;

        if (entry->type != LIMINE_MEMMAP_USABLE) continue;
        total_usable_ram += entry->length;
        if (pmm_region_count >= PMM_MAX_REGIONS)  continue;

        // Skip conventional memory (below 1 MiB, physical 0x0–0xFFFFF).
        //
        // Although Limine marks parts of this range as USABLE, BIOS/UEFI SMM
        // handlers continue to read and write it at runtime (IVT, BDA, EBDA,
        // BIOS shadow RAM).  If xHCI DMA targets (DCBAA, TRB rings, event ring,
        // input contexts) land here the controller reads back firmware-corrupted
        // data and returns Context State Error (code 17) on Address Device,
        // triggering an endless restart loop on every USB replug.
        //
        // Extended memory (>= 1 MiB) is exclusive to the OS after handoff.
        // The old single-region allocator implicitly used only that range by
        // always picking the largest region; this filter restores that guarantee.
        if (entry->base < 0x100000ULL) continue;

        // Align base up to page boundary.
        uint64_t base = (entry->base + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1ULL);
        uint64_t end  = entry->base + entry->length;
        if (base >= end) continue;   // region too small after alignment

        pmm_regions[pmm_region_count].bump = base;
        pmm_regions[pmm_region_count].end  = end;
        pmm_region_count++;
    }

    if (pmm_region_count == 0) {
        print((char*)"PMM: no usable memory regions above 1 MiB!");
        hcf();
    }

    // Print summary.
    print((char*)"PMM: usable regions (>= 1 MiB):");
    to_str((uint64_t)pmm_region_count, str); print(str);
    to_hex(pmm_regions[0].bump, str);
    print((char*)"PMM: first region base:"); print(str);
    to_hex(max_hhdm_size, str);
    print((char*)"PMM: max_hhdm_size:"); print(str);
}

// ── alloc_phys_page ───────────────────────────────────────────────────────────
// Return the physical address of a free 4 KiB page.
// Drains the freelist before touching the bump pointer.

// Reserved, unpublished memory only. Bound work between gate handoffs; the
// caller's interrupt state decides whether a handoff is safe at this boundary.
static void pmm_zero(uint64_t phys,uint64_t bytes){
    auto* destination=(uint8_t*)(HHDM+phys);
    while(bytes){
        uint64_t chunk=bytes>65536?65536:bytes;
        uint64_t words=chunk/8;
        __asm__ volatile("rep stosq":"+D"(destination),"+c"(words):"a"(0ull):"memory");
        bytes-=chunk;
#ifndef PMM_HOST_TEST
        kernel_gate_checkpoint();
#endif
    }
}

static uint64_t try_alloc_phys_page() {
    uint64_t phys=0;
    {
        PmmGuard guard;
        if (pmm_free_head) {
            PhysFreeNode* node = pmm_free_head;
            pmm_free_head = node->next;
            pmm_free_count--;
            phys = (uint64_t)node - HHDM;
        } else if(!(phys=pmm_take_extent(1))) {
            while (pmm_cur_region < pmm_region_count) {
                PMMRegion& r = pmm_regions[pmm_cur_region];
                if (r.bump<=r.end && PAGE_SIZE<=r.end-r.bump) {
                    phys=r.bump;r.bump+=PAGE_SIZE;break;
                }
                pmm_cur_region++;
            }
        }
    }
    if(phys){
        pmm_zero(phys,PAGE_SIZE);
        return phys;
    }
    return 0;
}

uint64_t alloc_phys_page() {
    if(uint64_t phys=try_alloc_phys_page())return phys;
    print((char*)"PMM: OUT OF MEMORY!");
    hcf();
    return 0;   // unreachable
}

// ── alloc_phys_pages ──────────────────────────────────────────────────────────
// Allocate `count` contiguous 4 KiB physical pages.
// Zero-initialized via HHDM before returning.

static uint64_t try_alloc_phys_pages(uint64_t count) {
    if (count == 0) return 0;
    if (count == 1) return try_alloc_phys_page();

    if(count>UINT64_MAX/PAGE_SIZE) return 0;
    uint64_t size = count * PAGE_SIZE,addr=0;
    {
        PmmGuard guard;
        addr=pmm_take_extent(count);
        while (!addr && pmm_cur_region < pmm_region_count) {
            PMMRegion& r = pmm_regions[pmm_cur_region];
            if (r.bump<=r.end && size<=r.end-r.bump) {
                addr = r.bump;
                r.bump += size;
                break;
            }
            // Preserve shorter usable tails for smaller requests rather than
            // silently dropping them from accounting when advancing regions.
            if(r.bump<r.end){
                uint64_t pages=(r.end-r.bump)/PAGE_SIZE;
                pmm_return_extent(r.bump,pages);r.bump=r.end;
                addr=pmm_take_extent(count);
            }
            pmm_cur_region++;
        }
    }
    if(addr){
        pmm_zero(addr,size);
        return addr;
    }

    return 0;
}

uint64_t alloc_phys_pages(uint64_t count) {
    if (!count) return 0;
    if (uint64_t addr = try_alloc_phys_pages(count)) return addr;
    print((char*)"PMM: OUT OF CONTIGUOUS MEMORY!");
    hcf();
    return 0;
}

// ── free_phys_page ────────────────────────────────────────────────────────────
// Return a page to the PMM freelist.
// `phys` must be a PAGE_SIZE-aligned physical address previously returned by
// alloc_phys_page().  The page must not be mapped in any address space at the
// time of the call (or the caller must have unmapped it first).

void free_phys_page(uint64_t phys) {
    PmmGuard guard;
    PhysFreeNode* node = (PhysFreeNode*)(HHDM + phys);
    node->next         = pmm_free_head;
    pmm_free_head      = node;
    pmm_free_count++;
}

// Exclusive, page-aligned contiguous ownership is transferred to the PMM.
// HHDM remains mapped; no CPU/GPU/DMA consumer may retain these bytes.
static void free_phys_pages(uint64_t phys,uint64_t count) {
    if(!count)return;
    if(count==1){free_phys_page(phys);return;}
    PmmGuard guard;
    pmm_return_extent(phys,count);
}

// ── Memory Usage Helpers ─────────────────────────────────────────────────────

static inline uint64_t get_free_ram_count() {
    PmmGuard guard;
    uint64_t free = (uint64_t)pmm_free_count * PAGE_SIZE;
    for (int i = pmm_cur_region; i < pmm_region_count; i++) {
        free += (pmm_regions[i].end - pmm_regions[i].bump);
    }
    return free;
}

static inline uint64_t get_total_ram_count() {
    return total_usable_ram;
}

static inline uint64_t get_mapped_ram_count() {
    uint64_t free = get_free_ram_count();
    if (free > total_usable_ram) return 0;
    return total_usable_ram - free;
}

// ── alloc_table ───────────────────────────────────────────────────────────────
// Allocate one zeroed page and return its VIRTUAL (HHDM) address.
// Used throughout the VMM to allocate page-table pages.

static inline volatile uint64_t* alloc_table(void) {
    uint64_t          phys = alloc_phys_page();
    volatile uint64_t* virt = (volatile uint64_t*)(HHDM + phys);
    for (int i = 0; i < 512; i++) virt[i] = 0;
    return virt;
}

// ── VMM helpers ───────────────────────────────────────────────────────────────

// descend — walk one level of the page table tree, allocating a child table
// if none exists.  Splits huge pages if a finer mapping is requested.
// We unconditionally add USER (0x04) to intermediate tables so that user mappings
// can be traversed. The final leaf PTE's USER bit dictates actual security.
static uint64_t g_shared_kernel_root=0;
static void (*g_kernel_tlb_shootdown)()=nullptr;
#ifndef PMM_HOST_TEST
static RecursiveSpinLock g_page_table_lock;
struct PagingBatchGuard:IrqSpinGuard {
    PagingBatchGuard():IrqSpinGuard(g_page_table_lock){++cpu_local().mapping_depth;}
    void touch(uint64_t va){if(va>=KERNELSPACE_BASE)cpu_local().mapping_dirty=true;}
    ~PagingBatchGuard(){
        auto& local=cpu_local();
        if(--local.mapping_depth==0&&local.mapping_dirty){
            local.mapping_dirty=false;
            if(g_kernel_tlb_shootdown)g_kernel_tlb_shootdown();
        }
    }
};
#else
struct PagingBatchGuard {void touch(uint64_t){}};
#endif

// Permanent high-half links make future driver mappings visible in every CR3.
static void paging_prepare_shared_kernel(){
    PagingBatchGuard guard;
    g_shared_kernel_root=read_cr3()&PTE_ADDR_MASK;
    auto* root=(volatile uint64_t*)(HHDM+g_shared_kernel_root);
    for(unsigned i=256;i<512;++i)if(!(root[i]&PRESENT))
        root[i]=((uint64_t)alloc_table()-HHDM)|PRESENT|WRITABLE;
}

static inline volatile uint64_t* descend(volatile uint64_t* parent, size_t idx, int level, uint64_t user_flag) {
    uint64_t e = parent[idx];

    if (!(e & PRESENT)) {
        volatile uint64_t* child = alloc_table();
        uint64_t phys = (uint64_t)child - HHDM;
        parent[idx] = (phys & PTE_ADDR_MASK) | PRESENT | WRITABLE | user_flag;
        return child;
    }

    // Split a 1 GiB huge page into 512 × 2 MiB pages.
    if (level == 3 && (e & HUGE)) {
        uint64_t flags = e & ~(PTE_ADDR_MASK | HUGE);
        uint64_t base  = e & PDP_1G_ADDR_MASK;
        volatile uint64_t* pd = alloc_table();
        for (int i = 0; i < 512; i++)
            pd[i] = (base + ((uint64_t)i << 21)) | flags | PRESENT | HUGE;
        uint64_t phys = (uint64_t)pd - HHDM;
        parent[idx] = (phys & PTE_ADDR_MASK) | (flags & ~HUGE) | PRESENT | WRITABLE;
        return pd;
    }

    // Split a 2 MiB huge page into 512 × 4 KiB pages.
    if (level == 2 && (e & HUGE)) {
        uint64_t flags = e & ~(PTE_ADDR_MASK | HUGE);
        uint64_t base  = e & PD_2M_ADDR_MASK;
        volatile uint64_t* pt = alloc_table();
        for (int i = 0; i < 512; i++)
            pt[i] = (base + ((uint64_t)i << 12)) | flags | PRESENT;
        uint64_t phys = (uint64_t)pt - HHDM;
        parent[idx] = (phys & PTE_ADDR_MASK) | (flags & ~HUGE) | PRESENT | WRITABLE;
        return pt;
    }

    return (volatile uint64_t*)(HHDM + (e & PTE_ADDR_MASK));
}

// ── map_page ──────────────────────────────────────────────────────────────────
// Map virtual address `va` → physical address `pa` with `flags` in the
// CURRENT address space (CR3).  PRESENT is always added.

void map_page_in(uint64_t pml4_phys, uint64_t va, uint64_t pa, uint64_t flags) {
    PagingBatchGuard guard;
    if(va>=KERNELSPACE_BASE&&g_shared_kernel_root)pml4_phys=g_shared_kernel_root;
    volatile uint64_t* pml4 = (volatile uint64_t*)(HHDM + (pml4_phys & PTE_ADDR_MASK));
    
    // Intermediate tables only get the USER bit if we are mapping a user address.
    uint64_t intermediate_user_flag = (va < KERNELSPACE_BASE) ? 0x04ULL : 0ULL;

    volatile uint64_t* pdpt = descend(pml4, PML4_INDEX(va), 4, intermediate_user_flag);
    volatile uint64_t* pd   = descend(pdpt, PDPT_INDEX(va), 3, intermediate_user_flag);
    volatile uint64_t* pt   = descend(pd,   PD_INDEX(va),   2, intermediate_user_flag);
    pt[PT_INDEX(va)] = (pa & PTE_ADDR_MASK) | (flags | PRESENT);
    if(va>=KERNELSPACE_BASE)__asm__ volatile("invlpg (%0)"::"r"(va):"memory");
    guard.touch(va);
}

void map_page(uint64_t va, uint64_t pa, uint64_t flags) {
    map_page_in(read_cr3(), va, pa, flags);
    asm volatile("invlpg (%0)" :: "r"(va) : "memory");
}

// ── unmap_page ────────────────────────────────────────────────────────────────
// Unmap `va` from the current address space by clearing its PTE.
// Flushes the TLB entry.  Does nothing if the page was not mapped (idempotent).
// NOTE: this does NOT free the backing physical page — call free_phys_page()
// separately if the physical memory should be reclaimed.

void unmap_page(uint64_t va) {
    PagingBatchGuard guard;
    uint64_t root=va>=KERNELSPACE_BASE&&g_shared_kernel_root?g_shared_kernel_root:read_cr3()&PTE_ADDR_MASK;
    volatile uint64_t* pml4 = (volatile uint64_t*)(HHDM+root);

    uint64_t pml4e = pml4[PML4_INDEX(va)];
    if (!(pml4e & PRESENT)) return;
    volatile uint64_t* pdpt = (volatile uint64_t*)(HHDM + (pml4e & PTE_ADDR_MASK));

    uint64_t pdpte = pdpt[PDPT_INDEX(va)];
    if (!(pdpte & PRESENT)) return;
    if (pdpte & HUGE) {
        // 1 GiB mapping — caller should not be unmapping individual pages here;
        // just clear this entry and flush.
        pdpt[PDPT_INDEX(va)] = 0;
        guard.touch(va);
        asm volatile("invlpg (%0)" :: "r"(va) : "memory");
        return;
    }
    volatile uint64_t* pd = (volatile uint64_t*)(HHDM + (pdpte & PTE_ADDR_MASK));

    uint64_t pde = pd[PD_INDEX(va)];
    if (!(pde & PRESENT)) return;
    if (pde & HUGE) {
        pd[PD_INDEX(va)] = 0;
        guard.touch(va);
        asm volatile("invlpg (%0)" :: "r"(va) : "memory");
        return;
    }
    volatile uint64_t* pt = (volatile uint64_t*)(HHDM + (pde & PTE_ADDR_MASK));

    pt[PT_INDEX(va)] = 0;
    guard.touch(va);
    asm volatile("invlpg (%0)" :: "r"(va) : "memory");
}

// ── MMIO / ECAM mapping helpers ───────────────────────────────────────────────

void map_ecam_region(uint64_t phys_base, uint64_t virt_base, uint64_t size,
                     void (*progress)() = nullptr) {
    PagingBatchGuard guard;
    for (uint64_t offset = 0; offset < size; offset += PAGE_SIZE) {
        map_page(virt_base + offset, phys_base + offset,
                 WRITABLE | CACHE_DISABLE | WRITE_THROUGH);
        // A full segment is 65,536 pages with IRQs masked. Poll once per
        // page table without splitting the batch into separate TLB shootdowns.
        // The callback must not allocate, block or enable interrupts.
        if (progress && (offset + PAGE_SIZE) % (512 * PAGE_SIZE) == 0) progress();
    }
}

void map_mmio_region(uint64_t phys_base, uint64_t virt_base, uint64_t size) {
    PagingBatchGuard guard;
    for (uint64_t offset = 0; offset < size; offset += PAGE_SIZE)
        map_page(virt_base + offset, phys_base + offset,
                 WRITABLE | CACHE_DISABLE | WRITE_THROUGH | NX);
}

// ── Huge-page helpers (used for HHDM identity map and EFI) ───────────────────

void map_2m(uint64_t va, uint64_t pa, uint64_t flags) {
    PagingBatchGuard guard;
    uint64_t root=va>=KERNELSPACE_BASE&&g_shared_kernel_root?g_shared_kernel_root:read_cr3()&PTE_ADDR_MASK;
    volatile uint64_t* pml4 = (volatile uint64_t*)(HHDM+root);
    uint64_t intermediate_user_flag = (va < KERNELSPACE_BASE) ? 0x04ULL : 0ULL;
    
    volatile uint64_t* pdpt = descend(pml4, PML4_INDEX(va), 4, intermediate_user_flag);
    volatile uint64_t* pd   = descend(pdpt, PDPT_INDEX(va), 3, intermediate_user_flag);
    pd[PD_INDEX(va)] = (pa & PD_2M_ADDR_MASK) | (flags | PRESENT | WRITABLE | HUGE);
    guard.touch(va);
    asm volatile("invlpg (%0)" :: "r"(va) : "memory");
}

void map_range_huge(uint64_t va, uint64_t pa, uint64_t len, uint64_t flags) {
    PagingBatchGuard guard;
    // Callers supply page-aligned addresses; lengths may include a partial
    // final page. Saturate the subtraction so that tail cannot wrap uint64_t.
    while (len) {
        uint64_t step = PAGE_SIZE;
        if (len >= (1ULL << 21) && ((va | pa) & ((1ULL << 21) - 1)) == 0) {
            step = 1ULL << 21;
            map_2m(va, pa, flags);
        } else {
            map_page(va, pa, flags);
        }
        if (len <= step) break;
        va += step; pa += step; len -= step;
    }
}

static void map_hhdm_usable(uint64_t flags) {
    // Keep Limine's mappings for ACPI, bootloader data, modules, and the
    // framebuffer. Do not turn every reserved hole below the highest firmware
    // address into ordinary write-back RAM. Drivers map their own MMIO as UC.
    auto* memmap = memmap_req.response;
    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        auto* entry = memmap->entries[i];
        if (entry->type != LIMINE_MEMMAP_USABLE || !entry->length) continue;
        map_range_huge(HHDM + entry->base, entry->base, entry->length, flags);
    }
}

// ── User / kernel address space separation ────────────────────────────────────
//
// x86-64 4-level paging divides the 48-bit VA space cleanly at PML4 entry 256:
//   entries 0–255   → user half  (canonical low addresses, bit 47 = 0)
//   entries 256–511 → kernel half (canonical high addresses, bit 47 = 1)
//
// Every process has its own PML4.  The kernel half is SHARED: all PML4s point
// to the same PDPT pages for indices 256–511, so kernel mappings (HHDM,
// drivers, heap) are visible in every address space automatically.
//
// create_user_page_table()
//   Allocates a fresh PML4.  The top 256 entries are copied from the CURRENT
//   PML4 (kernel half), giving the new space instant access to all kernel
//   mappings.  The bottom 256 entries are zeroed (clean user half).
//   Returns the PHYSICAL address of the new PML4 — store this in the PCB.
//
// switch_to_cr3(pml4_phys)
//   Writes CR3, flushing the entire TLB.  Pass the physical address returned
//   by create_user_page_table() or the kernel's own PML4 physical address.

uint64_t create_user_page_table() {
    PagingBatchGuard guard;
    // Allocate and zero a new PML4.
    volatile uint64_t* new_pml4 = alloc_table();
    uint64_t           new_phys  = (uint64_t)new_pml4 - HHDM;

    // Current PML4 (kernel's address space).
    volatile uint64_t* cur_pml4 = (volatile uint64_t*)(HHDM+(g_shared_kernel_root?g_shared_kernel_root:read_cr3()&PTE_ADDR_MASK));

    // Copy kernel half (entries 256–511) so kernel mappings are instantly
    // reachable from the new address space without any extra mapping work.
    for (int i = 256; i < 512; i++)
        new_pml4[i] = cur_pml4[i];

    // Entries 0–255 remain zero: clean user address space.

    return new_phys;
}

// The caller has stopped the task and disabled interrupts. Never release the
// active CR3, kernel-half mappings, or externally owned window surfaces.
static void destroy_user_page_table(uint64_t physical) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    release_user_address_space(physical,
        [](uint64_t page){return (volatile uint64_t*)(HHDM+page);},
        [](uint64_t page){free_phys_page(page);});
    if(flags&(1u<<9))__asm__ volatile("sti" ::: "memory");
}

// switch_to_cr3 — activate an address space by writing CR3.
// Flushes the TLB completely (no PCID / ASID support yet).
static inline void switch_to_cr3(uint64_t pml4_phys) {
    asm volatile("mov %0, %%cr3" :: "r"(pml4_phys) : "memory");
}

#endif // paging_h
