#pragma once
#include <stddef.h>
#include "vfs.h"
#include "../core/spinlock.h"
#ifndef STORAGE_HOST_TEST
#include "../core/irq_spinlock.h"
using RuntimeReportGuard=IrqSpinGuard;
#else
// Exercise the same lock with distinct host-thread IDs, without privileged
// interrupt instructions. Kernel callers use CPU IDs with preemption disabled.
struct RuntimeReportGuard {
    RecursiveSpinLock& lock;
    inline static uint32_t next_id=0;
    inline static thread_local uint32_t id=0;
    explicit RuntimeReportGuard(RecursiveSpinLock& value):lock(value){
        if(!id)id=__atomic_add_fetch(&next_id,1u,__ATOMIC_RELAXED);
        lock.lock(id);
    }
    ~RuntimeReportGuard(){lock.unlock();}
};
#endif

// Read-only, fixed-storage diagnostic file. Publishing has no heap allocation,
// RTC timestamp read or truncate. Its own lock avoids waiting for USB/filesystem
// operations. Never schedule or touch user memory while that short lock is held.
template<size_t Capacity> struct RuntimeReport {
    static_assert(Capacity<=8192,"Runtime report read scratch must fit the kernel stack");
    vnode node{};
    char bytes[Capacity]{};
    vnode* mount_point=nullptr;
    RecursiveSpinLock snapshot_lock;
    static uint64_t read(vnode* vn,void* out,uint64_t length,uint64_t offset){
        if(!out&&length)return 0;
        auto* self=(RuntimeReport*)vn->fs_data;
        uint8_t snapshot[Capacity];
        {
            RuntimeReportGuard guard(self->snapshot_lock);
            if(offset>=vn->size)return 0;
            if(length>vn->size-offset)length=vn->size-offset;
            if(length)memcpy(snapshot,self->bytes+offset,length);
        }
        // A caller's destination can fault. Copy only after releasing the
        // snapshot lock and restoring interrupts; no heap allocation is needed.
        if(length)memcpy(out,snapshot,length);
        return length;
    }
    static int stat(vnode* vn,file_info* info){
        if(!info)return -1;
        auto* self=(RuntimeReport*)vn->fs_data;
        uint64_t length;
        {RuntimeReportGuard guard(self->snapshot_lock);length=vn->size;}
        info->size=length;return 0;
    }
    inline static vfs_ops ops{.read=read,.stat=stat};
    bool attach(vnode* point){
        node={};node.type=VnodeType::FILE;node.ops=&ops;node.fs_data=this;
        mount_point=point;return restore_mount();
    }
    bool restore_mount(){
        // Root selection clears the VFS mount table. Keep the published
        // bytes/size and restore the attachment to the retained runtime tree.
        if(!mount_point)return false;
        if(vfs_follow_mount(mount_point)==&node)return true;
        return vfs_mount(mount_point,&node)==0;
    }
    bool publish(const void* source,uint64_t length){
        if(length>Capacity||(!source&&length))return false;
        RuntimeReportGuard guard(snapshot_lock);
        if(length)memcpy(bytes,source,length);
        node.size=length;++node.revision;
        return true;
    }
};
