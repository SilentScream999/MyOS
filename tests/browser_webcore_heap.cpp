#include <cassert>
#include <cstring>
#define NATIVE_HOST_TEST
#include "user/browser/webcore/DocumentHeap.h"

static uint64_t native_call(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) { return -1; }

int main()
{
    DocumentHeap heap;
    assert(!heap.allocate(0) && !heap.allocate(UINT64_MAX));
    native_memory::fail_requests = true;
    assert(!heap.allocate(16) && !heap.committed);
    native_memory::fail_requests = false;
    auto* first = heap.allocate(32);
    auto* middle = heap.allocate(1024);
    auto* last = heap.allocate(20);
    auto initial = heap.committed;
    heap.release(first);
    heap.release(last);
    heap.release(middle);
    assert(heap.allocate(initial - sizeof(DocumentHeap::Block)) == first);
    assert(heap.committed == initial);
    heap.release(first);

    // Exercise both sides of a split used by posix_memalign, including
    // a prefix whose payload is empty.
    for (unsigned prefix = 0; prefix <= 4096; prefix += 16) {
        auto* raw = static_cast<uint8_t*>(heap.allocate(8192));
        auto* aligned = reinterpret_cast<DocumentHeap::Block*>(raw + prefix);
        DocumentHeap::split(reinterpret_cast<DocumentHeap::Block*>(raw) - 1, aligned, prefix);
        heap.release(raw);
        memset(aligned + 1, 42, 2048);
        heap.release(aligned + 1);
    }
    assert(heap.committed == initial);

    struct Slot { uint8_t* ptr; unsigned size; };
    Slot slots[1024] { };
    unsigned state = 213;
    for (unsigned i = 0; i < 30000; ++i) {
        state = 1664525 * state + 1013904223;
        unsigned n = state >> 22;
        auto& slot = slots[n];
        if (slot.ptr) {
            for (unsigned j = 0; j < slot.size; ++j)
                assert(slot.ptr[j] == static_cast<uint8_t>(n));
            heap.release(slot.ptr);
        }
        slot.size = 1 + state % 4096;
        slot.ptr = static_cast<uint8_t*>(heap.allocate(slot.size));
        assert(slot.ptr && !(reinterpret_cast<uintptr_t>(slot.ptr) % 16));
        memset(slot.ptr, n, slot.size);
    }
    for (auto& slot : slots)
        heap.release(slot.ptr);
    assert(!heap.allocate(DocumentHeap::limit));
}
