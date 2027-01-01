#pragma once
#include "user/native_memory.h"
#include "src/core/ipc_abi.h"

// Only the full WebCore guest needs tens of thousands of simultaneous
// allocations. Use exact small classes and eight subdivisions per size octave,
// skip empty bins with a bitmap, and coalesce physical neighbors on
// release, and never merge across independent kernel reservations.
struct DocumentHeap {
    static constexpr uint64_t limit = IPC_WEBCORE_HEAP_BYTES;
    // Only free payloads need list links. A zero-length prefix from
    // posix_memalign coalesces on release but cannot enter a free list.
    static_assert(limit < UINT32_MAX);
    struct Block;
    struct Links { Block* next; Block** owner; };
    struct alignas(16) Block {
        Block* previous;
        uint32_t size;
        bool hasNext, free;
        Block* next() {
            return hasNext ? reinterpret_cast<Block*>(reinterpret_cast<uint8_t*>(this+1)+size) : nullptr;
        }
        Links& links() {return *reinterpret_cast<Links*>(this+1);}
    };
    static_assert(sizeof(Block)==16 && sizeof(Links)<=16);
    static constexpr unsigned binCount=192;
    Block* bins[binCount] { };
    uint64_t occupied[binCount/64] { };
    uint64_t committed = 0;

    // A 16 KiB JSC cell block must begin on a 16 KiB boundary. A
    // general allocation header between successive blocks would leave
    // a nearly block-sized gap each time. Share one ordinary allocation
    // and track its aligned slots here, outside the collector's memory.
    static constexpr unsigned cellBytes=16384, slots=15;
    static constexpr unsigned batchSize=cellBytes*(slots+1)-sizeof(Block);
    struct Batch {
        void* owner;
        uint16_t used;
        uintptr_t start() const {
            return (uintptr_t(owner)+cellBytes-1)&~uintptr_t(cellBytes-1);
        }
        bool contains(uintptr_t addr) const {
            return addr-start()<slots*cellBytes;
        }
    };
    static constexpr unsigned maxBatches=limit/(batchSize+sizeof(Block));
    Batch batches[maxBatches]{};
    unsigned batchCount=0;
    Batch* cellBatch(void* ptr) {
        if(uintptr_t(ptr)&(cellBytes-1))return nullptr;
        for(unsigned i=0;i<batchCount;++i)
            if(batches[i].contains(uintptr_t(ptr)))return &batches[i];
        return nullptr;
    }
    void* allocateCell() {
        unsigned i=0;
        while(i<batchCount && batches[i].used==(1u<<slots)-1)++i;
        if(i==batchCount){
            if(i==maxBatches)return nullptr;
            auto* owner=allocate(batchSize);
            if(!owner)return nullptr;
            batches[i]={owner,0};
            ++batchCount;
        }
        auto& b=batches[i];
        unsigned index=__builtin_ctz(~unsigned(b.used));
        b.used|=1u<<index;
        return reinterpret_cast<void*>(b.start()+index*cellBytes);
    }
    // Small malloc requests share a 16 KiB cell-sized slot. The header
    // and the free chain live inside this charged slot. No JSC cell is
    // overlaid and aligned allocations still use the general allocator.
    static constexpr unsigned smallLimit=128;
    struct alignas(16) Small {
        Small* next;
        Small** owner;
        void* chain;
        uint16_t size, used, top;
        void detach() {
            *owner=next;
            if(next)next->owner=owner;
            owner=nullptr;
        }
        void attach(Small*& head) {
            next=head;
            owner=&head;
            if(next)next->owner=&this->next;
            head=this;
        }
    };
    static_assert(sizeof(Small)==32 && cellBytes<65536);
    Small* partial[smallLimit/16]{};
    // The private arena grows from a fixed base. Record only full
    // slots inside the first heap-sized span. Outside it, fall back
    // to general blocks and never read an unmarked slot as metadata.
    uintptr_t base=0;
    static constexpr unsigned markWords=limit/cellBytes/64;
    uint64_t smallMarks[markWords]{};
    Small* smallSlot(void* ptr) const {
        auto index=(uintptr_t(ptr)-base)/cellBytes;
        if(index>=markWords*64 || !(smallMarks[index/64]&(1ull<<(index%64))))return nullptr;
        return reinterpret_cast<Small*>(base+index*cellBytes);
    }
    void* allocateObject(uint64_t bytes) {
        if(!bytes || bytes>smallLimit)return allocate(bytes);
        unsigned index=(bytes-1)/16;
        auto*& head=partial[index];
        if(!head){
            auto* p=allocateCell();
            if(!p)return allocate(bytes);
            auto cell=(uintptr_t(p)-base)/cellBytes;
            if(cell>=markWords*64){
                release(p);
                return allocate(bytes);
            }
            smallMarks[cell/64]|=1ull<<(cell%64);
            auto* slot=static_cast<Small*>(p);
            *slot={nullptr,nullptr,nullptr,uint16_t((index+1)*16),0,sizeof(Small)};
            slot->attach(head);
        }
        auto* slot=head;
        auto* ptr=slot->chain;
        if(ptr)slot->chain=*static_cast<void**>(ptr);
        else{
            ptr=reinterpret_cast<uint8_t*>(slot)+slot->top;
            slot->top+=slot->size;
        }
        ++slot->used;
        if(!slot->chain && slot->top+slot->size>cellBytes)slot->detach();
        return ptr;
    }
    bool fixedSize(void* p) {
        return smallSlot(p)||cellBatch(p);
    }
    uint64_t usable(void* ptr) {
        if(auto* slot=smallSlot(ptr))return slot->size;
        return cellBatch(ptr)?cellBytes:(static_cast<Block*>(ptr)-1)->size;
    }
    static unsigned bucket(uint64_t size)
    {
        if(size<256)return size>>4;
        unsigned exponent=63-__builtin_clzll(size);
        return 16+(exponent-8)*8+unsigned(size>>(exponent-3))-8;
    }

    void insert(Block* block)
    {
        block->free=true;
        if(!block->size)return;
        unsigned index=bucket(block->size);
        auto& head = bins[index];
        occupied[index/64]|=uint64_t(1)<<(index%64);
        block->links()={};
        block->links().owner = &head;
        block->links().next = head;
        if (head)
            head->links().owner = &block->links().next;
        head = block;
    }

    void unlink(Block* block)
    {
        block->free=false;
        if(!block->size)return;
        *block->links().owner = block->links().next;
        if (block->links().next)
            block->links().next->links().owner = block->links().owner;
        unsigned index=bucket(block->size);
        if(!bins[index])occupied[index/64]&=~(uint64_t(1)<<(index%64));
    }

    Block* take(uint64_t size)
    {
        unsigned first=bucket(size);
        for(unsigned word=first/64;word<binCount/64;++word){
            uint64_t candidates=occupied[word];
            if(word==first/64)candidates&=~uint64_t(0)<<(first%64);
            while(candidates){
                unsigned index=word*64+__builtin_ctzll(candidates);
                for(auto* b=bins[index];b;b=b->links().next){
                    if(b->size>=size){unlink(b);return b;}
                }
                candidates&=candidates-1;
            }
        }
        auto bytes = (size + sizeof(Block) + 262143) & ~262143ull;
        if (bytes > limit - committed)
            return nullptr;
        auto* b = static_cast<Block*>(native_memory::reserve(bytes));
        if (!b)
            return nullptr;
        if(!committed)base=uintptr_t(b)&~uintptr_t(cellBytes-1);
        committed += bytes;
        *b = { nullptr, uint32_t(bytes - sizeof(Block)), false, false };
        return b;
    }

    static void split(Block* b, Block* next, uint64_t size)
    {
        next->size = b->size - size - sizeof(Block);
        next->previous = b;
        next->hasNext = b->hasNext;
        if (next->hasNext)
            next->next()->previous = next;
        next->free = false;
        b->hasNext = true;
        b->size = size;
    }

    void* allocate(uint64_t size)
    {
        if (!size || size > limit - sizeof(Block))
            return nullptr;
        size = (size + 15) & ~15ull;
        auto* b = take(size);
        if (!b)
            return nullptr;
        if (b->size >= size + sizeof(Block) + 16) {
            auto* next = reinterpret_cast<Block*>(reinterpret_cast<uint8_t*>(b + 1) + size);
            split(b, next, size);
            insert(next);
        }
        return b + 1;
    }

    // JavaScriptCore requests page-aligned blocks repeatedly. Recycle the
    // unused suffix as well as the prefix of an over-aligned allocation.
    void trim(Block* block, uint64_t bytes)
    {
        if (bytes >= block->size)
            return;
        auto size = (bytes + 15) & ~15ull;
        if (block->size < size + sizeof(Block) + 16)
            return;
        auto* tail = reinterpret_cast<Block*>(reinterpret_cast<uint8_t*>(block + 1) + size);
        split(block, tail, size);
        release(tail + 1);
    }

    static void merge(Block* b)
    {
        auto* next = b->next();
        b->size += sizeof(Block) + next->size;
        b->hasNext = next->hasNext;
        if (b->hasNext)
            b->next()->previous = b;
    }

    bool resize(Block* block,uint64_t bytes)
    {
        if (!bytes || bytes>limit-sizeof(Block)) return false;
        if (bytes>block->size) {
            auto* adjacent=block->next();
            if (!adjacent || !adjacent->free ||
                bytes>block->size+sizeof(Block)+adjacent->size) return false;
            unlink(adjacent);
            merge(block);
        }
        trim(block,bytes);
        return true;
    }

    void release(void* payload)
    {
        if (!payload)
            return;
        if(auto* slot=smallSlot(payload)){
            if(--slot->used){
                *static_cast<void**>(payload)=slot->chain;
                slot->chain=payload;
                if(!slot->owner)slot->attach(partial[slot->size/16-1]);
                return;
            }
            if(slot->owner)slot->detach();
            auto cell=(uintptr_t(slot)-base)/cellBytes;
            smallMarks[cell/64]&=~(1ull<<(cell%64));
            payload=slot; // Last object returns the full slot to its batch.
        }
        if(auto* batch=cellBatch(payload)){
            unsigned index=(uintptr_t(payload)-batch->start())/cellBytes;
            batch->used&=~(1u<<index);
            if(batch->used)return;
            // The entire reservation is available for general use again.
            payload=batch->owner;
            *batch=batches[--batchCount];
        }
        auto* b = static_cast<Block*>(payload) - 1;
        if (b->hasNext && b->next()->free) {
            unlink(b->next());
            merge(b);
        }
        if (b->previous && b->previous->free) {
            b = b->previous;
            unlink(b);
            merge(b);
        }
        insert(b);
    }
};
