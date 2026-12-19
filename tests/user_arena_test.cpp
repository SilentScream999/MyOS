#include <cassert>
#include <cstdint>
#include <cstdio>
#include <set>
#include "src/core/user_arena.h"
#include "src/core/ipc_abi.h"
struct IO {
    std::set<uint64_t> pages;
    unsigned checkpoints=0;
    bool mapped(uint64_t at){return pages.count(at);}
    void install(uint64_t at){assert(pages.insert(at).second);}
    void checkpoint(){++checkpoints;}
};
int main(){
    IO io;uint64_t used=0;
    assert(!user_arena_allocate(used,0,io));
    assert(!user_arena_allocate(used,UINT64_MAX,io));
    assert(!user_arena_allocate(used,64*1024*1024+1,io));
    assert(!used&&io.pages.empty());
    assert(user_arena_allocate(used,1,io)==USER_ARENA_BASE&&used==4096);
    assert(user_arena_allocate(used,65536,io)==USER_ARENA_BASE+4096&&used==69632);
    assert(io.checkpoints==2);
    uint64_t before=used;io.pages.insert(USER_ARENA_BASE+used+4096);
    assert(!user_arena_allocate(used,8192,io)&&used==before);
    assert(!io.pages.count(USER_ARENA_BASE+used)); // all-or-nothing collision
    io.pages.erase(USER_ARENA_BASE+used+4096);
    uint64_t other=0;IO second;
    assert(user_arena_allocate(other,4096,second)==USER_ARENA_BASE); // private address space
    uint64_t tabUsed=IPC_WEBCORE_HEAP_BYTES-4096;
    assert(!user_arena_allocate(tabUsed,1,io));
    assert(user_arena_allocate(tabUsed,1,io,IPC_WEBCORE_HEAP_BYTES));
    assert(tabUsed==IPC_WEBCORE_HEAP_BYTES);
    assert(!user_arena_allocate(tabUsed,1,io,IPC_WEBCORE_HEAP_BYTES));
    used=USER_ARENA_BYTES-4096;
    assert(!user_arena_allocate(used,4097,io));
    assert(user_arena_allocate(used,4096,io)==USER_ARENA_BASE+USER_ARENA_BYTES-4096);
    assert(!user_arena_allocate(used,1,io));
    puts("PASS: user arena limits, alignment, overlap refusal, private ownership and 64 KiB handoffs");
}
