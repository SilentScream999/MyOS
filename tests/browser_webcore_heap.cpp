#include <cassert>
#include <cstring>
#include "user/browser/webcore/PageWire.h"
#include "src/core/ipc_abi.h"
#define NATIVE_HOST_TEST
#define NATIVE_HOST_ARENA_BYTES IPC_WEBCORE_HEAP_BYTES
#include "user/browser/webcore/DocumentHeap.h"

static uint64_t native_call(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) { return -1; }

int main()
{
    // Treat the renderer as untrusted, including the final datagram.
    using namespace WebFrame;
    Reply frame{magic, maxBytes, 1, height, width, 0, height};
    auto& link = frame.links[0];
    link = {0, 0, width, height, "https://example.org/"};
    assert(frame.valid());
    frame.scroll=1;
    assert(!frame.valid());
    frame.total++;
    assert(frame.valid());
    frame.scroll=0;
    frame.columns--;
    assert(!frame.valid());
    frame.columns++;
    frame.bytes++;
    assert(!frame.valid());
    frame.bytes = 1;
    frame.rows--;
    assert(!frame.valid());
    frame.rows++;
    frame.count = maxLinks+1;
    assert(!frame.valid());
    frame.count = 1;
    link.right = 0;
    assert(!frame.valid());
    link.right = width;
    link.href[0] = '\n';
    assert(!frame.valid());
    memset(link.href, 'a', sizeof(link.href));
    assert(!frame.valid());
    link.href[511] = 0;
    assert(frame.valid());
    frame.title[127] = 'x';
    assert(!frame.valid());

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
        heap.trim(aligned, 2049);
        assert(aligned->size == 2064);
        heap.release(raw);
        memset(aligned + 1, 42, 2048);
        heap.release(aligned + 1);
    }
    assert(heap.committed == initial);

    auto* live=static_cast<uint8_t*>(heap.allocate(256));
    auto* block=reinterpret_cast<DocumentHeap::Block*>(live)-1;
    memset(live,55,256);
    auto* guard=heap.allocate(16);
    assert(!heap.resize(block,257));
    heap.release(guard);
    assert(heap.resize(block,65535));
    assert(!heap.resize(block,UINT64_MAX));
    assert(heap.resize(block,129));
    for(unsigned i=0;i<129;++i)assert(live[i]==55);
    heap.release(live);
    assert(heap.allocate(initial-sizeof(DocumentHeap::Block))==first);
    heap.release(first);
    // Marked blocks share a charged allocation without storing headers
    // in collector-owned bytes. Exercise holes and non-LIFO release.
    static_assert(DocumentHeap::cellBytes==16384);
    void* cells[300]{};
    for(unsigned j=0;j<300;++j){
        auto* cell=cells[j]=heap.allocateCell();
        assert(cell&&!(uintptr_t(cell)%heap.cellBytes));
        assert(heap.usable(cell)==heap.cellBytes);
        memset(cell,j,heap.cellBytes);
    }
    assert(heap.batchCount==20 && heap.committed==initial*20);
    for(unsigned j=0;j<300;j+=2){
        heap.release(cells[j]);
        cells[j]=nullptr;
    }
    for(unsigned j=0;j<300;j+=2){
        cells[j]=heap.allocateCell();
        assert(cells[j]);
        memset(cells[j],j,heap.cellBytes);
    }
    assert(heap.batchCount==20 && heap.committed==initial*20);
    auto* other=heap.allocate(64000);
    assert(other && !heap.cellBatch(other));
    memset(other,42,64000);
    for(unsigned round=0;round<300;++round){
        unsigned j=round*113%300;
        for(unsigned n=0;n<heap.cellBytes;++n)
            assert(static_cast<unsigned char*>(cells[j])[n]==static_cast<unsigned char>(j));
        heap.release(cells[j]);
    }
    assert(!heap.batchCount&&heap.usable(other)>=64000);
    for(unsigned n=0;n<64000;++n)assert(static_cast<unsigned char*>(other)[n]==42);
    heap.release(other);
    auto before=heap.committed;
    auto* recycled=heap.allocate(initial-sizeof(DocumentHeap::Block));
    assert(recycled&&heap.committed==before);
    heap.release(recycled);
    // Mixed tiny and ordinary malloc traffic with live collector cells.
    // Releasing a slot must not leave its address marked for later reuse.
    {
        auto* held=heap.allocateCell();
        assert(held && !heap.smallSlot(held) && heap.fixedSize(held));
        memset(held,77,heap.cellBytes);
        auto* guard=heap.allocate(48);
        assert(guard && !heap.fixedSize(guard));
        memset(guard,81,48);
        static void* allocated[16384]{};
        for(unsigned pass=0;pass<3;++pass){
            for(unsigned i=0;i<16384;++i){
                unsigned n=1+(i%heap.smallLimit);
                auto* obj=heap.allocateObject(n);
                assert(obj && !(uintptr_t(obj)%16) && heap.smallSlot(obj));
                assert(heap.fixedSize(obj) && heap.usable(obj)==((n+15)&~15u));
                memset(obj,i+pass,heap.usable(obj));
                allocated[i]=obj;
            }
            for(unsigned j=0;j<16384;++j){
                unsigned i=(j*2311)%16384;
                auto* obj=static_cast<uint8_t*>(allocated[i]);
                for(unsigned n=0;n<heap.usable(obj);++n)assert(obj[n]==uint8_t(i+pass));
                heap.release(obj);
                if(j%3==2){
                    auto* reuse=heap.allocateObject(1+(i%heap.smallLimit));
                    assert(reuse && heap.smallSlot(reuse));
                    memset(reuse,53,heap.usable(reuse));
                    heap.release(reuse);
                }
            }
            for(auto* slot:heap.partial)assert(!slot);
            for(auto mask:heap.smallMarks)assert(!mask);
            for(unsigned j=0;j<heap.cellBytes;++j)assert(static_cast<uint8_t*>(held)[j]==77);
            for(unsigned j=0;j<48;++j)assert(static_cast<uint8_t*>(guard)[j]==81);
        }
        heap.release(held);
        heap.release(guard);
        assert(heap.batchCount==0);
        assert(!heap.allocateObject(UINT64_MAX) && !heap.allocateObject(0));
        auto* large=heap.allocateObject(heap.smallLimit+1);
        assert(large && !heap.fixedSize(large) && heap.usable(large)>heap.smallLimit);
        heap.release(large);
    }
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
            if (i%3) {
                auto requested=1u+((state>>8)%6144);
                auto* header=reinterpret_cast<DocumentHeap::Block*>(slot.ptr)-1;
                auto old=header->size;
                if(heap.resize(header,requested)){
                    for(unsigned j=0;j<slot.size && j<requested;++j)
                        assert(slot.ptr[j]==static_cast<uint8_t>(n));
                    slot.size=requested;
                    memset(slot.ptr,n,requested);
                    continue;
                }
                assert(header->size==old);
            }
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
    // Fill all remaining reservations including those past the reader arena.
    constexpr size_t chunk=8u<<20;
    while (DocumentHeap::limit-heap.committed >= chunk)
        assert(heap.allocate(chunk-sizeof(DocumentHeap::Block)));
    auto left=DocumentHeap::limit-heap.committed;
    if(left)assert(heap.allocate(left-sizeof(DocumentHeap::Block)));
    assert(heap.committed==IPC_WEBCORE_HEAP_BYTES);
    assert(!heap.allocate(chunk));
    assert(heap.allocate(32)); // Free blocks remain reusable at the cap.
}
