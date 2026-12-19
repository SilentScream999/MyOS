#pragma once
#include "user/native_memory.h"
#include "src/core/ipc_abi.h"

// Only the full WebCore guest needs tens of thousands of simultaneous
// allocations. Search free blocks by size, coalesce physical neighbors on
// release, and never merge across independent kernel reservations.
struct DocumentHeap {
    static constexpr uint64_t limit = IPC_WEBCORE_HEAP_BYTES;
    struct alignas(16) Block {
        uint64_t size;
        Block* next;
        Block* previous;
        Block* nextFree;
        Block** owner;
        bool free;
    };
    Block* bins[32] { };
    uint64_t committed = 0;

    static unsigned bucket(uint64_t size) { return 63 - __builtin_clzll(size | 1); }

    void insert(Block* block)
    {
        auto& head = bins[bucket(block->size)];
        block->free = true;
        block->owner = &head;
        block->nextFree = head;
        if (head)
            head->owner = &block->nextFree;
        head = block;
    }

    static void unlink(Block* block)
    {
        *block->owner = block->nextFree;
        if (block->nextFree)
            block->nextFree->owner = block->owner;
        block->free = false;
    }

    Block* take(uint64_t size)
    {
        for (unsigned i = bucket(size); i < 32; ++i) {
            for (auto* b = bins[i]; b; b = b->nextFree) {
                if (b->size >= size) {
                    unlink(b);
                    return b;
                }
            }
        }
        auto bytes = (size + sizeof(Block) + 262143) & ~262143ull;
        if (bytes > limit - committed)
            return nullptr;
        auto* b = static_cast<Block*>(native_memory::reserve(bytes));
        if (!b)
            return nullptr;
        committed += bytes;
        *b = { bytes - sizeof(Block), nullptr, nullptr, nullptr, nullptr, false };
        return b;
    }

    static void split(Block* b, Block* next, uint64_t size)
    {
        next->size = b->size - size - sizeof(Block);
        next->previous = b;
        next->next = b->next;
        if (next->next)
            next->next->previous = next;
        next->free = false;
        b->next = next;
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

    static void merge(Block* b)
    {
        auto* next = b->next;
        b->size += sizeof(Block) + next->size;
        b->next = next->next;
        if (b->next)
            b->next->previous = b;
    }

    void release(void* payload)
    {
        if (!payload)
            return;
        auto* b = static_cast<Block*>(payload) - 1;
        if (b->next && b->next->free) {
            unlink(b->next);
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
