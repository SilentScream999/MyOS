#pragma once
#include "gpu_video_surfaces.h"
// VCS0 is serialized independently of BCS/RCS. Only the kernel emits packets.
// Keep the previous surface private to the successful caller and generation.
static bool vcs_user_span(uint64_t addr,unsigned size){
    if(!addr || addr>=USERSPACE_END || size>USERSPACE_END-addr)return false;
    while(size){
        unsigned n=size>65536?65536:size;
        if(!firmware_diag::writable(addr,n))return false;
        addr+=n;size-=n;
    }
    return true;
}
namespace vcs_runtime {
static unsigned lock,owner,last_w,last_h,last_number,slot,dirty_end;
static uint64_t generation;
static unsigned last_surface;
static bool sleeping;
struct Pending {
    GpuRing ring;
    avc_probe::Picture pic;
    unsigned pid,number,seq;
    uint64_t ticket,started;
    int retirement=0;
    bool retired=false;
    bool abandoned=false;
};
static Pending pending;
static uint64_t active_since;
struct Unlock { ~Unlock(){__atomic_store_n(&lock,0,__ATOMIC_RELEASE);} };

// Invalidate independent cache lines in parallel where the CPU supports it.
// The fence is mandatory before reading any reconstructed pixels.
static void invalidate(uint8_t* image,unsigned bytes){
    unsigned a=7,b,c=0,d;
    asm volatile("cpuid":"+a"(a),"=b"(b),"+c"(c),"=d"(d));
    if(b&(1u<<23)){
        for(unsigned i=0;i<bytes;i+=64)
            asm volatile("clflushopt (%0)"::"r"(image+i):"memory");
    }else gpu_clflush_nofence(image,bytes);
    gpu_mfence();
}
static void read_pixels(uint64_t pixels,uint8_t* image,avc_probe::Picture pic){
    invalidate(image,pic.pitch()*(pic.uv()+((pic.h/2+31)&~31u)));
    avc_probe::detile((uint8_t*)pixels,image,pic);
}
// Retire hardware without consuming the caller's ticket or touching user
// memory. S3 keeps this result until the original caller collects it.
static int retire_pending(){
    auto& q=pending;
    if(q.retired)return q.retirement;
    auto* regs=(volatile uint32_t*)g_igpu.mmio_virt;
    bool ok=gpu_fence_wait(&q.ring,q.seq)&&*q.ring.fence_cpu==q.seq;
    unsigned errors=ok?regs[0x12800/4]&0xfbff:0;
    ok=vcs_stop(q.ring)&&ok;
    regs[0xa270/4]=0x10000;
    unsigned spins=1000000;
    while(spins&&(regs[0xd88/4]&1))--spins;
    q.retired=true;
    __atomic_store_n(&active_since,0,__ATOMIC_RELEASE);
    if(!ok||!spins){vcs_memory=nullptr;return q.retirement=-5;}
    if(errors){gpu_log_hex("VCS0 AVC decode error flags",errors);return q.retirement=-9;}
    return q.retirement=0;
}
static int64_t finish(uint64_t pixels,bool retain=false){
    auto& q=pending;
    int retired=retire_pending();
    q.ticket=0;
    if(retired)return retired;
    auto pic=q.pic;
    if(pic.destination){
        if(!retain)return -2;
        TtyIrqGuard guard;
        auto& s=video_pool::surfaces[(pic.destination-avc_probe::bytes)/video_pool::stride];
        s={generation,q.pid,pic.w,pic.h,0};
    }else{
        if(!pixels)return -2;
        read_pixels(pixels,vcs_memory+IGPU_RING_BYTES+4096+pic.dst(),pic);
    }
    last_surface=pic.destination;
    owner=q.pid;slot=pic.frame&1;last_w=pic.w;last_h=pic.h;last_number=q.number;
    return generation;
}
// A compositor failure can reset the GT between begin and collect.
static void abort_pending(){
    if(__atomic_exchange_n(&lock,1,__ATOMIC_ACQUIRE))return;
    Unlock unlock;
    if(pending.ticket)finish(0);
    owner=0;
}
// Called by the desktop watchdog or on process exit. Never access user
// memory when retiring an abandoned submission.
static void reap(unsigned pid){
    if(pid){
        // Retire user holds even when another producer owns the VCS lock.
        // Outstanding hardware/jobs keep their independent ticket/reader pins.
        TtyIrqGuard guard;
        if(owner==pid)owner=0;
        for(auto& s:video_pool::surfaces)if(s.pid==pid){s.token=0;s.pid=0;}
        if(pending.ticket&&pending.pid==pid)pending.abandoned=true;
    }
    uint64_t since=__atomic_load_n(&active_since,__ATOMIC_ACQUIRE);
    if(!pid&&(!since||gpu_tsc()-since<=GPU_TIMEOUT_TSC))return;
    if(__atomic_exchange_n(&lock,1,__ATOMIC_ACQUIRE))return;
    Unlock unlock;
    if(pending.ticket&&(pid?pending.pid==pid:gpu_tsc()-pending.started>GPU_TIMEOUT_TSC))
        finish(0);
}
// Caller owns lock. A failed retirement clears vcs_memory and cannot reclaim.
static bool retirement_ready(){
    if(!vcs_memory||pending.ticket||owner)return false;
    auto* regs=(volatile uint32_t*)(g_igpu.mmio_virt+0x12000);
    uint32_t control=regs[GPU_RING_CTL/4],mode=regs[GPU_RING_MI_MODE/4];
    return control!=UINT32_MAX&&mode!=UINT32_MAX&&!(control&GPU_RING_VALID)&&(mode&(1u<<9));
}
}
static __attribute__((noinline)) int64_t sys_avc_decode(uint64_t addr,uint64_t size,uint64_t try_collect=0){
    using namespace vcs_runtime;
    while(__atomic_load_n(&sleeping,__ATOMIC_ACQUIRE))sleep_ms(1);
    // Completed surfaces remain readable even after a later engine failure.
    if(g_current_task&&size==sizeof(WyzAvcSurface)&&vcs_user_span(addr,size)){
        WyzAvcSurface op;
        memcpy(&op,(void*)addr,sizeof(op));
        if(__atomic_exchange_n(&lock,1,__ATOMIC_ACQUIRE))return -3;
        Unlock unlock;
        auto* s=video_pool::find(g_current_task->pid,op.ticket);
        if(!s)return -4;
        if(!op.pixels){TtyIrqGuard guard;s->token=0;return 0;}
        unsigned bytes=s->w*s->h*3/2;
        if(op.capacity<bytes||!vcs_user_span(op.pixels,bytes))return -2;
        read_pixels(op.pixels,video_pool::pixels[s-video_pool::surfaces],{s->w,s->h,0});
        return 0;
    }
    if(!vcs_memory||!g_gpu_ready||g_gpu_fw_released||g_gpu_quarantine_sources||!g_current_task)return -1;
    if(!addr&&(size==0||size==1))return 1;
    if(!addr&&size==2)return video_pool::ready?WYZ_AVC_SURFACES:-1;
    bool split=size==sizeof(WyzAvcBegin),collect=size==sizeof(WyzAvcCollect);
    if((!split&&!collect&&size!=sizeof(WyzAvc)&&size!=WYZ_AVC_V1_SIZE)||!vcs_user_span(addr,size))return -2;
    unsigned pid=g_current_task->pid;
    if(__atomic_exchange_n(&lock,1,__ATOMIC_ACQUIRE))return -3;
    Unlock unlock;
    if(!vcs_memory)return -1;
    if(collect){
        WyzAvcCollect c;
        memcpy(&c,(void*)addr,sizeof(c));
        if(!pending.ticket||pending.pid!=pid||pending.ticket!=c.ticket)return -4;
        // Let the caller sleep outside the kernel and VCS lock. Do the
        // output page walk only once the fence is ready for collection.
        if(try_collect==1&&!pending.retired&&gpu_tsc()-pending.started<GPU_TIMEOUT_TSC){
            gpu_clflush_nofence(pending.ring.fence_cpu,4);gpu_mfence();
            if(*pending.ring.fence_cpu!=pending.seq)return WYZ_AVC_PENDING;
        }
        if(pending.pic.destination)return finish(0,!c.pixels);
        return finish(vcs_user_span(c.pixels,pending.pic.w*pending.pic.h*3/2)?c.pixels:0);
    }
    if(pending.ticket)return -3;
    WyzAvc j{};
    memcpy(&j,(void*)addr,size==WYZ_AVC_V1_SIZE?__builtin_offsetof(WyzAvc,cabac):sizeof(j));
    avc_probe::Picture pic{j.width,j.height,0};
    if(!pic.valid()||j.length<2||j.length>WYZ_AVC_MAX||j.bits<8||j.bits>=8*j.length||
       j.bits>=65536*8||j.log2_frame<4||j.log2_frame>16||j.number>=(1u<<j.log2_frame)||
       j.qp>51||j.init_qp>51||j.chroma < -12||j.chroma>12||j.alpha < -6||j.alpha>6||
       j.beta < -6||j.beta>6||j.predicted>1||j.direct>1||j.constrained>1||j.filter>1||
       j.cabac>1||j.transform8>1||j.cabac_init>2||((!j.cabac||!j.predicted)&&j.cabac_init)||
       (!j.predicted&&j.number)||!vcs_user_span(j.nal,j.length)||
       (!split&&!vcs_user_span(j.pixels,pic.w*pic.h*3/2)))return -2;
    if(j.predicted){
        if(owner!=pid||!generation||j.previous!=generation||pic.w!=last_w||pic.h!=last_h||
           j.number!=((last_number+1)&((1u<<j.log2_frame)-1)))return -4;
        pic.frame=slot?2:1;
        pic.reference=last_surface;
    }
    if(split&&((WyzAvcBegin*)addr)->reserved==1){
        if(!video_pool::ready)return -1;
        unsigned old_pid=0;
        {
            TtyIrqGuard guard;
            for(auto& s:video_pool::surfaces){
                if(s.token||s.readers||s.offset()==pic.reference)continue;
                pic.destination=s.offset();old_pid=s.pid;
                // A failed or abandoned writer can leave partial pixels.
                // Only successful collection assigns the new owner.
                s.pid=0;break;
            }
        }
        if(!pic.destination)return -8;
        unsigned index=(pic.destination-avc_probe::bytes)/video_pool::stride;
        if(!gpu_video_surface_allocate(index))return -1;
        if(old_pid!=pid){
            auto* dst=video_pool::pixels[index];
            memset(dst,0,video_pool::stride);
            gpu_clflush_nofence(dst,video_pool::stride);
        }
    }
    auto* data=vcs_memory+IGPU_RING_BYTES+4096;
    // The indirect bitstream region is read-only to VCS. Retain zero padding
    // after the high water mark, including bytes copied by a rejected request.
    if(j.length>dirty_end)dirty_end=j.length;
    memcpy(data,(void*)j.nal,j.length);
    if((data[0]&0x9f)!=(j.predicted?1:5)||!(data[0]&0x60))return -2;
    owner=0;
    // Clear stale bitstream padding and surfaces before changing streams.
    auto* padding=data+j.length;
    unsigned touched=j.predicted?dirty_end:avc_probe::bytes;
    uint64_t remaining=touched-j.length;
    asm volatile("rep stosb" : "+D"(padding), "+c"(remaining) : "a"(0) : "memory");
    gpu_clflush_nofence(data,touched);
    dirty_end=j.length;
    gpu_mfence();
    auto* regs=(volatile uint32_t*)g_igpu.mmio_virt;
    constexpr unsigned req=0xa270/4,ack=0xd88/4;
    if((regs[req]|regs[ack])&1)return -3;
    regs[req]=0x10001;
    unsigned spins=1000000;
    while(spins&&!(regs[ack]&1))--spins;
    GpuRing r{};
    r.regs=regs+0x12000/4;r.cpu=(volatile uint32_t*)vcs_memory;
    r.size=IGPU_RING_BYTES;r.fence_cpu=(volatile uint32_t*)(data-4096);
    r.fence_gfx=g_vcs_base+IGPU_RING_BYTES;
    if(spins && !(r.regs[GPU_RING_CTL/4]&GPU_RING_VALID)){
        *r.fence_cpu=0;gpu_clflush_nofence(r.fence_cpu,4);gpu_mfence();
        uint32_t seq=0;
        if(!gpu_ring_hw_start(&r,(uint32_t)g_vcs_base)&&
           avc_probe::emit(r,(uint32_t)r.fence_gfx+4096,pic,j.length,&j)&&gpu_emit_fence(&r,&seq,false)){
            gpu_ring_commit(&r);
            pending={r,pic,pid,j.number,seq,++generation,gpu_tsc()};
            if(split)__atomic_store_n(&active_since,pending.started,__ATOMIC_RELEASE);
            return split?(int64_t)generation:finish(j.pixels);
        }
        vcs_stop(r);
    }
    regs[req]=0x10000;
    spins=1000000;
    while(spins&&(regs[ack]&1))--spins;
    vcs_memory=nullptr;return -5;
}
