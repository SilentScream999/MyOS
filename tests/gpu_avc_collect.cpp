// Exercise collection and cleanup with CPU-backed fence and MMIO storage.
#include <cassert>
#include <cstring>
#include "src/drivers/gpu_avc_probe.h"
constexpr uint64_t USERSPACE_END=1ull<<47;
constexpr unsigned IGPU_RING_BYTES=32768;
static constexpr uint64_t g_vcs_base=0x10000000;
alignas(4096) static uint8_t memory[IGPU_RING_BYTES+4096+avc_probe::bytes];
static uint8_t* vcs_memory=memory;
static unsigned regs[0x14000/4],fence=1,stops;
static struct {uintptr_t mmio_virt;} g_igpu{(uintptr_t)regs};
static struct Task {unsigned pid;} task{7},*g_current_task=&task;
static bool g_gpu_ready=true,g_gpu_fw_released,g_gpu_quarantine_sources;
static bool vcs_stop(GpuRing&){++stops;return true;}
static void gpu_log_hex(const char*,unsigned){}
namespace firmware_diag {static bool writable(uint64_t addr,uint64_t){return addr>=4096;}}
struct TtyIrqGuard {};
static bool gpu_video_surface_allocate(unsigned){return false;}
static void (*waiter)();
static void sleep_ms(unsigned){assert(waiter);waiter();}
#include "src/drivers/gpu_avc_runtime.h"
static void post(){
    using namespace vcs_runtime;
    GpuRing r{};r.fence_cpu=&fence;
    owner=0;active_since=gpu_tsc();
    pending={r,{16,16,0},7,0,1,++generation,active_since};
}
int main(){
    using namespace vcs_runtime;
    assert(sys_avc_decode(0,1)==1);
    uint8_t pixels[386]{};
    memset(memory+IGPU_RING_BYTES+4096+avc_probe::output,77,8192);
    post();
    WyzAvcCollect c{generation,(uintptr_t)(pixels+1)};
    auto collect=[&](){return sys_avc_decode((uintptr_t)&c,sizeof(c));};
    task.pid=8;assert(collect()==-4);reap(8);assert(!stops);
    task.pid=7;++c.ticket;assert(collect()==-4);--c.ticket;
    fence=0;
    assert(sys_avc_decode((uintptr_t)&c,sizeof(c),1)==WYZ_AVC_PENDING);
    assert(pending.ticket==c.ticket&&!stops&&!pixels[1]&&!lock);
    fence=1;
    assert(collect()==1&&owner==7&&stops==1&&!active_since);
    assert(!pixels[0]&&!pixels[385]);for(int i=1;i<=384;++i)assert(pixels[i]==77);
    assert(collect()==-4);
    post();c.ticket=generation;c.pixels=1;
    assert(collect()==-2&&!owner&&!pending.ticket&&stops==2);
    post();reap(7);assert(!pending.ticket&&stops==3);
    post();active_since=pending.started=gpu_tsc()-GPU_TIMEOUT_TSC-1;
    reap(0);assert(!pending.ticket&&stops==4);
    post();abort_pending();assert(!pending.ticket&&stops==5);
    post();regs[0x12800/4]=1;c.ticket=generation;c.pixels=(uintptr_t)(pixels+1);
    assert(collect()==-9&&!owner&&stops==6);
    regs[0x12800/4]=0;
    alignas(4096) static uint8_t tiled[8192];
    memset(tiled,99,sizeof(tiled));
    video_pool::pixels[0]=tiled;video_pool::ready=true;
    assert(sys_avc_decode(0,2)==WYZ_AVC_SURFACES);
    post();pending.pic.destination=avc_probe::bytes;
    c={generation,0};
    assert(collect()==generation&&last_surface==avc_probe::bytes);
    WyzAvcSurface op{generation,(uintptr_t)(pixels+1),383};
    auto access=[&](){return sys_avc_decode((uintptr_t)&op,sizeof(op));};
    assert(access()==-2);op.capacity=384;
    task.pid=8;assert(access()==-4);task.pid=7;
    assert(!access()&&!pixels[0]&&!pixels[385]);
    for(int i=1;i<=384;++i)assert(pixels[i]==99);
    auto* pin=video_pool::acquire(7,generation,16,16);
    assert(pin&&pin->readers==1);
    op.pixels=0;assert(!access()&&access()==-4&&pin->readers==1);
    video_pool::drop(pin);assert(!video_pool::surfaces[0].readers);
    // S3 retires hardware, but preserves the original caller's collection.
    // The wake command probe may overwrite the old fence: never wait on it
    // again or consume a different caller's completion after wake.
    post();c={generation,(uintptr_t)(pixels+1)};
    unsigned before=stops;uint64_t ticket=pending.ticket;
    assert(!retire_pending()&&pending.retired&&pending.ticket==ticket);
    assert(!owner&&!active_since&&stops==before+1);
    assert(!retire_pending()&&stops==before+1); // Retire exactly once.
    fence=0;
    sleeping=true;
    waiter=[](){assert(sleeping&&pending.ticket&&pending.retired);sleeping=false;};
    assert(sys_avc_decode((uintptr_t)&c,sizeof(c),1)==ticket);
    assert(owner==7&&!pending.ticket&&stops==before+1);
    for(int i=1;i<=384;++i)assert(pixels[i]==77);
    assert(collect()==-4);
    // Closing during the sleep-owned lock records cleanup rather than
    // losing it; release can discard the result without a second GPU wait.
    fence=1;post();assert(!retire_pending());
    before=stops;lock=1;reap(7);
    assert(pending.ticket&&pending.abandoned&&pending.retired&&stops==before);
    assert(finish(0)==-2&&!pending.ticket&&stops==before);lock=0;
}
