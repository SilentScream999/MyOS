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
// On success the child no longer owns any page of the submitted range.
// Parent releases an acquired surface with ordinary munmap.
static inline int browser_publish(uint32_t* pixels,unsigned width,unsigned height){
    IpcSurface s={(uintptr_t)pixels,width,height};
    return browser_ipc(0,IPC_PUBLISH,&s,sizeof(s));
}
static inline int browser_acquire(uint32_t peer,IpcSurface* out){
    return browser_ipc(peer,IPC_ACQUIRE,out,sizeof(*out));
}
