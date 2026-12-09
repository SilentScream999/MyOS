#ifndef heap_h
#define heap_h

// ── heap.h ────────────────────────────────────────────────────────────────────
// Kernel heap: kmalloc / kfree / krealloc
//
// DESIGN — two-level allocator:
//
//   Level 1 — Physical page pool (backing store)
//     Uses alloc_phys_pages() for contiguous extents from pagingstuff.h.
//     Pages are reachable via the HHDM linear mapping set up before init_heap()
//     is called.  The heap does NOT maintain its own page freelist — that is
//     the PMM's responsibility.
//
//   Level 2 — Variable-size block allocator (first-fit free list)
//     A doubly-linked list of HeapBlock headers threads through the heap arena.
//     kmalloc()   — first-fit scan; splits a block if there is room for a
//                   minimum-size remainder.
//     kfree()     — marks the block free and coalesces with adjacent free
//                   blocks so fragmentation stays bounded.
//     krealloc()  — in-place grow if the next block is free and large enough,
//                   otherwise alloc + copy + free.
//
// THREAD SAFETY: IRQ-safe CPU-owned metadata lock. Arena reservation/clearing
// and realloc copying happen outside it; never schedule while holding it.
//
// USAGE:
//   Call init_heap() once, after init_physical_allocator() and after
//   map_hhdm_usable() (HHDM must be valid).  Then kmalloc / kfree freely.
//
// DEPENDENCIES:
//   pagingstuff.h  — alloc_phys_pages(), HHDM, PAGE_SIZE
//   helpers.h      — print(), hcf()
// ──────────────────────────────────────────────────────────────────────────────

#include <stdint.h>
#include <stddef.h>
#include "pagingstuff.h"
#include "helpers.h"

#ifndef HEAP_HOST_TEST
#include "stall_metrics.h"
static RecursiveSpinLock g_heap_lock;
struct heap_guard:IrqSpinGuard {
    uint64_t started;
    heap_guard():IrqSpinGuard(g_heap_lock),started(stall_clock()){}
    ~heap_guard(){g_cpu_stalls[cpu_local().index].heap_hold.add(stall_clock()-started);}
};
#else
#ifndef HEAP_HOST_GUARD
struct heap_guard {};
#endif
#endif

// ── Configuration ──────────────────────────────────────────────────────────────

// Initial arena size in pages (4 KiB each).  1024 pages = 4 MiB.
// The heap grows automatically by HEAP_GROW_PAGES when it runs out of space.
#define HEAP_INITIAL_PAGES  1024u
#define HEAP_GROW_PAGES     256u

// Minimum allocation alignment (bytes).
// 16 bytes satisfies all x86-64 ABI requirements including SSE/AVX.
#define HEAP_ALIGN  16u

// A block is only split if the remainder is at least this large (header +
// minimum payload).  Smaller remainders are left as internal fragmentation
// rather than creating unusable slivers.
#define HEAP_MIN_SPLIT  (sizeof(HeapBlock) + HEAP_ALIGN)

// ── Block header ───────────────────────────────────────────────────────────────
// Lives immediately before each allocation's payload.
// `size` includes the header itself; payload = size - sizeof(HeapBlock).

struct HeapBlock {
    uint64_t   size;    // total bytes: header + payload (always HEAP_ALIGN multiple)
    bool       free;
    uint8_t    padding[7]; // Pad bool to 8 bytes
    HeapBlock* prev;    // previous block in arena publication order (nullptr for first)
    HeapBlock* next;    // next block in address order (nullptr for last)
    uint64_t   magic;   // 0xDEADBEEFCAFEBABE — detects header corruption
    uint64_t   reserved; // Padding to make header 48 bytes (divisible by 16)
} __attribute__((packed));

static_assert(sizeof(HeapBlock) == 48, "HeapBlock header must be exactly 48 bytes for 16-byte alignment");

static bool heap_adjacent(const HeapBlock* left, const HeapBlock* right) {
    return (uint64_t)left + left->size == (uint64_t)right;
}

#define HEAP_MAGIC  0xDEADBEEFCAFEBABEULL

// ── Module globals ─────────────────────────────────────────────────────────────

static HeapBlock* g_heap_head       = nullptr;
static HeapBlock* g_heap_tail       = nullptr;
static uint64_t   g_heap_bytes_used = 0;   // live payload bytes (for debugging)

// ── Internal helpers ───────────────────────────────────────────────────────────

static inline uint64_t heap_align_up(uint64_t v, uint64_t align) {
    return (v + align - 1) & ~(align - 1);
}

// Validate a block header; panic on corruption.
static inline void heap_check(HeapBlock* b, const char* ctx) {
    if (b->magic != HEAP_MAGIC) {
        print((char*)"[heap] CORRUPTION in:");
        print((char*)ctx);
        char detail[32];
        print((char*)"[heap] Header address:");to_hex((uint64_t)b,detail);print(detail);
        print((char*)"[heap] Header magic:");to_hex(b->magic,detail);print(detail);
        print((char*)"[heap] Header size:");to_hex(b->size,detail);print(detail);
        hcf();
    }
}

// ── heap_grow ──────────────────────────────────────────────────────────────────
// Extend the heap arena by `pages` physical pages.
// HHDM preserves physical gaps; individual PMM pages cannot form an arena.
// Reserve a genuinely contiguous extent and merge only physically adjacent blocks.

static void heap_grow(uint32_t pages) {
    uint64_t bytes = (uint64_t)pages * PAGE_SIZE;

    // Own the extent before publishing it. Another CPU may grow concurrently;
    // each publishes its independent extent under the short metadata lock.
    uint64_t first_phys = alloc_phys_pages(pages);
    uint8_t* start      = (uint8_t*)(HHDM + first_phys);

    heap_guard guard;
    HeapBlock* nb = (HeapBlock*)start;
    nb->size  = bytes;
    nb->free  = true;
    nb->magic = HEAP_MAGIC;
    nb->prev  = g_heap_tail;
    nb->next  = nullptr;

    if (g_heap_tail) {
        heap_check(g_heap_tail, "heap_grow coalesce");
        g_heap_tail->next = nb;

        if (g_heap_tail->free && heap_adjacent(g_heap_tail, nb)) {
            // Absorb the new block into the existing free tail.
            g_heap_tail->size += bytes;
            g_heap_tail->next  = nullptr;
            return;
        }
    } else {
        g_heap_head = nb;
    }
    g_heap_tail = nb;
}

// ── init_heap ──────────────────────────────────────────────────────────────────
// Call once after init_physical_allocator() and map_hhdm_usable().

static void init_heap() {
    heap_grow(HEAP_INITIAL_PAGES);
    print((char*)"Heap: initialised (4 MiB initial arena).");
}

// ── kmalloc ────────────────────────────────────────────────────────────────────
// Allocate `size` bytes.  Returns a kernel virtual address (via HHDM).
// Returns nullptr if size == 0.  The returned pointer is HEAP_ALIGN aligned.

static void* kmalloc(uint64_t size) {
    if (size == 0) return nullptr;

    uint64_t payload = heap_align_up(size, HEAP_ALIGN);
    uint64_t need    = payload + sizeof(HeapBlock);

    for(;;){
        {
            heap_guard guard;
            // First-fit scan.
            HeapBlock* b = g_heap_head;
            while (b) {
                heap_check(b, "kmalloc scan");
                if (b->free && b->size >= need) break;
                b = b->next;
            }

            if (b) {
                // Split if the remainder would be usable.
                if (b->size >= need + HEAP_MIN_SPLIT) {
                    HeapBlock* rem  = (HeapBlock*)((uint8_t*)b + need);
                    rem->size  = b->size - need;
                    rem->free  = true;
                    rem->magic = HEAP_MAGIC;
                    rem->prev  = b;
                    rem->next  = b->next;

                    if (b->next) {
                        heap_check(b->next, "kmalloc split fix-next");
                        b->next->prev = rem;
                    } else {
                        g_heap_tail = rem;
                    }
                    b->next = rem;
                    b->size = need;
                }

                b->free = false;
                g_heap_bytes_used += (b->size - sizeof(HeapBlock));
                return (void*)((uint8_t*)b + sizeof(HeapBlock));
            }
        }
        // Drop the metadata lock (and restore IF) before reserving/clearing pages.
        uint32_t grow = (uint32_t)((need + PAGE_SIZE - 1) / PAGE_SIZE);
        if (grow < HEAP_GROW_PAGES) grow = HEAP_GROW_PAGES;
        heap_grow(grow);
    }
}

// ── kfree ──────────────────────────────────────────────────────────────────────
// Free a pointer returned by kmalloc or krealloc.
// Passing nullptr is a no-op (matches standard free() behaviour).

static void kfree(void* ptr) {
    heap_guard guard;
    if (!ptr) return;

    HeapBlock* b = (HeapBlock*)((uint8_t*)ptr - sizeof(HeapBlock));
    heap_check(b, "kfree");

    if (b->free) {
        print((char*)"[heap] DOUBLE FREE detected!");
        hcf();
    }

    g_heap_bytes_used -= (b->size - sizeof(HeapBlock));
    b->free = true;

    // Coalesce with next neighbour.
    if (b->next) {
        heap_check(b->next, "kfree coalesce-next");
        if (b->next->free && heap_adjacent(b, b->next)) {
            HeapBlock* n = b->next;
            b->size += n->size;
            b->next  = n->next;
            if (n->next) {
                heap_check(n->next, "kfree coalesce-next fix");
                n->next->prev = b;
            } else {
                g_heap_tail = b;
            }
        }
    }

    // Coalesce with prev neighbour.
    if (b->prev) {
        heap_check(b->prev, "kfree coalesce-prev");
        if (b->prev->free && heap_adjacent(b->prev, b)) {
            HeapBlock* p = b->prev;
            p->size += b->size;
            p->next  = b->next;
            if (b->next) {
                heap_check(b->next, "kfree coalesce-prev fix");
                b->next->prev = p;
            } else {
                g_heap_tail = p;
            }
        }
    }
}

// ── krealloc ───────────────────────────────────────────────────────────────────
// Resize an allocation.  Semantics match standard realloc():
//   krealloc(nullptr, size) == kmalloc(size)
//   krealloc(ptr,    0)     == kfree(ptr), returns nullptr
//   krealloc(ptr,    size)  == resize in place if possible, else alloc+copy+free

static void* krealloc(void* ptr, uint64_t new_size) {
    if (!ptr)      return kmalloc(new_size);
    if (!new_size) { kfree(ptr); return nullptr; }

    uint64_t old_payload;
    {
        heap_guard guard;
        HeapBlock* b = (HeapBlock*)((uint8_t*)ptr - sizeof(HeapBlock));
        heap_check(b, "krealloc");

        uint64_t payload     = heap_align_up(new_size, HEAP_ALIGN);
        uint64_t need        = payload + sizeof(HeapBlock);
        old_payload = b->size - sizeof(HeapBlock);

        // Already large enough — return as-is.
        if (b->size >= need) return ptr;

        // In-place grow: absorb a free next neighbour if it is large enough.
        if (b->next && b->next->free && heap_adjacent(b, b->next) && (b->size + b->next->size) >= need) {
            heap_check(b->next, "krealloc in-place");
            HeapBlock* n = b->next;
            b->size     += n->size;
            b->next      = n->next;
            if (n->next) {
                heap_check(n->next, "krealloc in-place fix");
                n->next->prev = b;
            } else {
                g_heap_tail = b;
            }
            g_heap_bytes_used += (b->size - sizeof(HeapBlock)) - old_payload;
            return ptr;
        }
    }

    // Both allocations remain owned by this caller while the lock is dropped.
    // In particular, do not hold the heap lock through kmalloc growth or copy.
    void* np = kmalloc(new_size);
    if (!np) return nullptr;   // OOM — original block untouched

    uint8_t* src = (uint8_t*)ptr;
    uint8_t* dst = (uint8_t*)np;
    for(uint64_t remaining=old_payload;remaining;){
        uint64_t chunk=remaining>65536?65536:remaining;
        uint64_t count=chunk;
        __asm__ volatile("rep movsb":"+D"(dst),"+S"(src),"+c"(count)::"memory");
        remaining-=chunk;
#ifndef HEAP_HOST_TEST
        kernel_gate_checkpoint();
#endif
    }

    kfree(ptr);
    return np;
}

// ── heap_dump ──────────────────────────────────────────────────────────────────

// One-shot boot cleanup, after recovery consumers retire. Detach only whole
// pages inside free blocks, preserving headers and every live allocation.
// Keep 4 MiB available for normal desktop allocations; no periodic trim work.
static uint64_t heap_reclaim_boot() {
    uint64_t available=0,reclaimed=0;
    {
        heap_guard guard;
        for(auto* b=g_heap_head;b;b=b->next){
            heap_check(b,"boot reclaim count");
            if(b->free)available+=b->size-sizeof(HeapBlock);
        }
    }
    constexpr uint64_t reserve=4*1024*1024;
    while(available>reserve+PAGE_SIZE){
        uint64_t start=0,bytes=0,overhead=0;
        {
            heap_guard guard;
            for(auto* b=g_heap_head;b;b=b->next){
                heap_check(b,"boot reclaim");
                if(!b->free)continue;
                uint64_t begin=heap_align_up((uint64_t)b+HEAP_MIN_SPLIT,PAGE_SIZE);
                uint64_t limit=(uint64_t)b+b->size;
                uint64_t end=limit&~(PAGE_SIZE-1);
                if(limit!=end && limit-end<HEAP_MIN_SPLIT)end-=PAGE_SIZE;
                uint64_t budget=(available-reserve)&~(PAGE_SIZE-1);
                if(end<=begin)continue;
                if(end-begin>budget)end=begin+budget;
                if(end<=begin)continue;
                // The tail contains its own header if an unaligned live
                // neighbor follows. Freed pages contain no heap metadata.
                if(end<limit){
                    overhead=sizeof(HeapBlock);
                    auto* tail=(HeapBlock*)end;
                    tail->size=limit-end;tail->free=true;tail->magic=HEAP_MAGIC;
                    tail->prev=b;tail->next=b->next;
                    if(b->next)b->next->prev=tail;else g_heap_tail=tail;
                    b->next=tail;
                }
                b->size=begin-(uint64_t)b;
                start=begin;bytes=end-begin;break;
            }
        }
        if(!bytes)break;
        free_phys_pages(start-HHDM,bytes/PAGE_SIZE);
        reclaimed+=bytes;available-=bytes+overhead;
#ifndef HEAP_HOST_TEST
        kernel_gate_checkpoint();
#endif
    }
    return reclaimed;
}

// Debug helper: walk the block list and print a one-line summary per block.

static void heap_dump() {
    char str[64];
    print((char*)"── Heap dump ───────────────────────");
    HeapBlock* b = g_heap_head;
    uint32_t   n = 0;
    while (b) {
        heap_check(b, "heap_dump");
        to_hex((uint64_t)b, str); print(str);
        print(b->free ? (char*)" FREE  sz=" : (char*)" USED  sz=");
        to_str(b->size, str); print(str);
        b = b->next;
        n++;
    }
    print((char*)"Total blocks:");
    to_str(n, str); print(str);
    print((char*)"Live payload bytes:");
    to_str(g_heap_bytes_used, str); print(str);
    print((char*)"────────────────────────────────────");
}

#endif // heap_h
