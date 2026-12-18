#pragma once
#include "src/core/ipc_abi.h"
#include "user/native_platform.h"
static inline int64_t browser_spawn(const char* path){
    unsigned n=0;
    while(n<256&&path[n])++n;
    if(!n||n==256)return IPC_INVALID;
    return native_platform_call(SYS_IPC,IPC_SPAWN,(uintptr_t)path,n+1);
}
// Pass the child PID in the parent and zero in the child.
static inline int browser_ipc(uint32_t peer,unsigned op,void* data,unsigned n){
    return (int)native_platform_call(SYS_IPC,((uint64_t)peer<<32)|op,(uintptr_t)data,n);
}
