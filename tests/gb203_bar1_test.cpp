#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <sys/mman.h>

#define STORAGE_HOST_TEST
static uint64_t g_tick_count;
static constexpr uint64_t tsc_hz=1000000;
static uint64_t ticks,tick_step;
static uint64_t rdtsc() {return ticks+=tick_step;}
static void print(char*) {}
static void task_exit() {}
static void task_sleep_ms(unsigned ms) {g_tick_count+=ms;}
static auto task_create(void(*f)(),unsigned,const char*) {return f;}
static void scheduler_add_task(void(*)()) {}
static constexpr uint64_t PCI_MMIO_VA_BASE=0x60000000, NX=8, CACHE_DISABLE=16, WRITE_THROUGH=32, WRITABLE=2;
static constexpr uint64_t gb203_bar0=0xd8000000,gb203_bar1=0xf800000000;
static uint64_t HHDM;
static struct { uint64_t physical,bytes; } gb203_surface{gb203_bar1,0x1680000};
static uint64_t g_master_buffer_capacity=0x1680000;
static bool g_needs_refresh;
struct limine_framebuffer {
    void* address;
    unsigned pitch,width,height,bpp;
};
static limine_framebuffer* fb;
static uint8_t* g_master_backbuffer;
static bool writable;
static void map_page(uint64_t va,uint64_t,uint64_t flags) {
    if (va==PCI_MMIO_VA_BASE+0x30000) writable=flags&WRITABLE;
}
static void unmap_page(uint64_t) {}
namespace nvidia::fw {
static std::vector<uint8_t> buffers[2];
static unsigned allocated;
struct Storage {
    uint64_t pa;
    uint8_t* allocate(unsigned bytes) {
        auto& data=buffers[allocated++];
        data.resize(bytes);
        return data.data();
    }
};
}
#include "../src/drivers/gb203_console.h"

using namespace nvidia;
using namespace nvidia::bar1;
int main() {
    constexpr uint64_t root=0x30000000,limit=0x3faf00000ULL;
    std::map<uint64_t,uint64_t> tables;
    auto read=[&](uint64_t p,uint64_t& v) {
        assert(p>=console && p<=limit-8 && !(p&7));
        v=tables[p];
        return true;
    };
    auto check=[&](bool expected,uint64_t alias=0) {
        Probe probe{};
        assert(walk(read,root,limit,probe)==expected);
        if (expected) assert(probe.alias==alias);
    };
    check(false);
    for (unsigned i=0;i<3;++i) tables[root+i*4096]=root+(i+1)*4096+0x12;
    const auto pd1=root+0x3000,pd0=root+0x4000;
    tables[pd1+8]=1;
    check(true,1ULL<<29);
    tables[pd1+8]=0;
    tables[pd1]=pd0|2;
    for (unsigned i=0;i<12;++i) tables[pd0+(244+i)*16]=(i<<21)|1;
    check(true,244ULL<<21);
    tables[pd0+255*16]=0;
    check(false);
    for (unsigned i=0;i<12;++i) tables[pd0+(244+i)*16]=0;
    for (unsigned i=0;i<12;++i) tables[pd0+i*16]=(i<<21)|1;
    check(true);
    for (auto bad:{0u,3u,5u,9u<<8|1,0x21u,0x11u,0x400001u}) {
        tables[pd0+11*16]=bad;
        check(false);
    }
    for (unsigned stride:{65536u,4096u}) {
        const auto table=root+0x5000;
        tables[pd0+11*16]=stride==65536 ? table|2 : 0;
        tables[pd0+11*16+8]=stride==4096 ? table|2 : 0;
        for (unsigned i=0;i<0x80000/stride;++i) tables[table+8*i]=(11<<21)+i*stride+1;
        check(true);
        tables[table+8*(0x80000/stride-1)]=0;
        check(false);
    }
    tables[root]=limit|2;
    check(false);
    tables[root]=root|4;
    check(false);

    // Model a repeating 64 KiB console and a selector with readback.
    auto mapped=mmap((void*)control,2*chunk,PROT_READ|PROT_WRITE,
                     MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(mapped==(void*)control);
    std::vector<uint8_t> pixels(console);
    for (unsigned i=0;i<blocks;++i) pixels[i*chunk+0x3ac4]=17;
    memcpy((void*)window,pixels.data(),chunk);
    HHDM=uint64_t(pixels.data())-gb203_bar1;
    g_master_backbuffer=pixels.data();
    limine_framebuffer original{pixels.data(),12288,3072,1920,32};
    fb=&original;
    selector()=123;
    assert(before() && !writable && selector()==123);
    original.width=3000;
    assert(!before());
    original.width=3072;
    original.height=1080;
    assert(!before());
    original.height=1920;
    original.bpp=24;
    assert(!before());
    original.bpp=32;
    --gb203_surface.bytes;
    assert(!before());
    ++gb203_surface.bytes;
    ++HHDM;
    assert(!before());
    --HHDM;
    g_master_backbuffer=nullptr;
    assert(!before());
    g_master_backbuffer=pixels.data();
    --g_master_buffer_capacity;
    assert(!before());
    ++g_master_buffer_capacity;
    std::string diag(trace::log.data,trace::log.used);
    for (auto reason:{"FAIL pitch","FAIL live surface","FAIL expected 32","FAIL boot surface",
                      "FAIL live framebuffer","FAIL master buffer","FAIL master capacity"})
        assert(diag.find(reason)!=std::string::npos);
    trace::log.used=0;
    for (unsigned i=0;i<blocks;++i) pixels[i*chunk+0x3ac4]=0;
    assert(!before() && selector()==123);
    assert(std::string(trace::log.data,trace::log.used).find("FAIL all 1440 BAR1 samples identical")!=std::string::npos);
    // Real 5F.1 geometry. Padding alone must never make a uniform screen pass.
    original={pixels.data(),16384,2560,1440,32};
    for (unsigned y=0;y<1440;++y) memset(pixels.data()+y*16384+10240,0xab,6144);
    trace::log.used=0;
    assert(!before() && selector()==123);
    assert(baseline.padded);
    for (unsigned j=0;j<4;++j) {
        assert(baseline.positions[j]/16384==j);
        assert(baseline.positions[j]%16384<10240 && baseline.positions[j]%4==0);
    }
    original.width=4097;
    assert(!layout());
    original.width=2559;
    assert(!layout());
    original.width=2560;
    for (unsigned i=0;i<blocks;++i) pixels[i*chunk+0xe7fc]=17;
    memset((void*)window,0,chunk);
    assert(!before() && selector()==123);
    *reinterpret_cast<volatile uint32_t*>(window+0xe7fc)=17;
    trace::log.used=0;
    assert(before() && !writable && selector()==123);
    assert(std::string(trace::log.data,trace::log.used).find("PASS padded pitch")!=std::string::npos);
    rm::StaticInfo info{1,0,limit,root,root+4096,root+8192,root+12288,1};
    info.region[0]={0,limit-1,0,0};
    assert(!compatible(info));
    info.region[0].base=console;
    assert(compatible(info));
    info.regions=17;
    assert(!restore(info) && selector()==123);
    info.regions=1;
    auto* first=(uint32_t*)window;
    *first=42;
    assert(!restore(info) && !writable && fb==&original && selector()==123);
    *first=0;
    // The mock repeats the same 64 KiB memory for every selector.
    // Place the mock directory path away from all sample offsets.
    auto* path=reinterpret_cast<uint64_t*>(window);
    info.bar1=root+0x5000;
    for (unsigned n=5;n<8;++n) path[n*512]=(root+(n+1)*4096)|2;
    path[8*512]=1;
    assert(restore(info) && !writable && trace::display_state()==trace::matched);
    assert(fb->address==pixels.data() && selector()==123 && !fw::allocated);
    assert(!trace::recovery_progress(trace::display_state()));
    ++trace::presents;
    assert(trace::recovery_progress(trace::display_state()));
    fb=&original;
    path[8*512]=0;
    assert(restore(info) && writable && trace::display_state()==trace::windowed);
    assert(fb->address==shadow && g_needs_refresh);
    ++trace::presents;
    assert(!trace::recovery_progress(trace::display_state()));
    shadow[3]=0x12345678;
    shadow[2560]=42;
    std::vector<uint32_t> snapshot(console/4);
    damage::snapshot=snapshot.data();
    damage::active=true;
    trace::persistent=true;
    // The experimental rate only affects a live 5080 session. Even a
    // retained rate after F10 cannot change the normal compositor cadence.
    trace::timed_hz=100;
    trace::timed_period_us=10000;
    constexpr uint64_t tsc=3000000000ULL;
    static_assert(display_pacing::owns_boot_display(1,0x2c0210de,0xf800000000,0xf800000000));
    static_assert(!display_pacing::owns_boot_display(2,0x2c0210de,0xf800000000,0xf800000000));
    static_assert(!display_pacing::owns_boot_display(1,0x2c0210de,0xf800000000,0xa0000000));
    display_pacing::PipeClock intel{};
    for (unsigned i=0;i<5;++i) intel.latch(0xfffffffeu+i,1+uint64_t(i)*50049000,tsc);
    assert(intel.period_us==16683);
    for (unsigned i=0;i<10;++i) intel.latch(20+i*2,1+uint64_t(i)*15000000,tsc);
    assert(intel.period_us==16683);
    display_pacing::Samples noisy{};
    for (unsigned t:{1u,5001u,10001u,20001u,25001u}) assert(noisy.add(t,1000));
    assert(!noisy.period());
    for (unsigned mode : {trace::normal,trace::requested,trace::held,trace::windowed,trace::changed}) {
        trace::display=mode;
        assert(cadence()==60);
        assert(frame_ticks(tsc,false,0)==tsc/60);
        assert(frame_ticks(tsc,true,intel.period_us)==50049000);
    }
    trace::display=trace::live;
    assert(cadence()==100);
    assert(frame_ticks(tsc,false,0)==30000000);
    trace::display=trace::frame_ready;
    assert(cadence()==100);
    trace::timed_period_us=5000;
    assert(frame_ticks(tsc,false,0)==15000000);
    assert(frame_ticks(tsc,true,intel.period_us)==50049000);
    intel.reset();
    assert(frame_ticks(tsc,true,intel.period_us)==tsc/60);
    trace::timed_period_us=16683;
    assert(frame_ticks(tsc,false,0)==50049000);
    trace::timed_period_us=0;
    puts("14B independent Intel counter wrap, 59.94 Hz, RTX 100/200 Hz, fallback and stale timer isolation passed");
    trace::timed_hz=0;
    trace::display=trace::live;
    assert(cadence()==60);
    present();
    assert(trace::display_state()==trace::frame_ready && trace::copied==0);
    present();
    assert(trace::display_state()==trace::frame_ready && previous[3]!=shadow[3]);
    assert(snapshot[3]==shadow[3] && !snapshot[2560]);
    assert(!trace::pause_frame(nullptr,0,0,0));
    shadow[3]^=1;
    damage::mark(3,4,0);
    present();
    assert(snapshot[3]!=shadow[3]); // in-flight snapshot is immutable
    trace::display=trace::live;
    present();
    assert(trace::display==trace::live); // too early for another publication
    ticks+=tsc_hz/60;
    present();
    assert(trace::display==trace::frame_ready && snapshot[3]==shadow[3]);
    assert(damage::queued.left[0]==3 && damage::queued.right[0]==4 && !damage::queued.right[1]);
    // At 200 Hz a busy mailbox must keep its pixels and sweep position.
    // Explicit damage beyond the current sweep must be published promptly.
    trace::timed_hz=200;
    shadow[3]^=1;
    constexpr unsigned far_pixel=1439*damage::stride+7;
    shadow[far_pixel]^=1;
    damage::mark(7,8,1439);
    present();
    assert(!damage::sweep.row && snapshot[3]!=shadow[3] && snapshot[far_pixel]!=shadow[far_pixel]);
    trace::display=trace::live;
    present();
    assert(trace::display==trace::frame_ready && damage::sweep.row==12);
    assert(snapshot[3]==shadow[3] && snapshot[far_pixel]==shadow[far_pixel]);
    assert(damage::queued.right[11]==2560 && !damage::queued.right[12]);
    assert(damage::queued.left[1439]==7 && damage::queued.right[1439]==8);
    shadow[far_pixel]^=1;
    trace::timed_hz=0;
    damage::active=false;
    trace::display=trace::held;
    present();
    assert(trace::display_state()==trace::held && selector()==123);
    trace::publish_recovery(trace::windowed);
    ++trace::presents;
    present();
    assert(first[2560]==0);
    assert(trace::recovery_progress(trace::display_state()));
    assert(first[3]==shadow[3] && trace::copied==1 && selector()==123);
    Budget b;
    for (unsigned i=0;i<8;++i) b.adjust(b.words,1000);
    assert(b.words==262144);
    for (unsigned i=0;i<8;++i) b.adjust(b.words,5000);
    assert(b.words==16384);
    shadow[2559]=77;
    shadow[chunk/4+15]=66;
    tick_step=5100;
    present();
    assert(first[2559]==77 && first[15]!=66 && trace::partial==1);
    assert(trace::peak_us>=5000 && trace::batches==2 && selector()==123);
    tick_step=0;
    present();
    assert(first[15]==66 && trace::batches==3 && trace::copied==3);
    present();
    assert(trace::batches==3 && selector()==123);
    force_blocks=1;
    present();
    assert(!force_blocks && trace::batches==4 && trace::copied==3+4*2560);
    assert(first[2560]==0 && selector()==123);
    auto before_error=first[3];
    selector()=UINT32_MAX;
    shadow[3]=0;
    g_tick_count+=100;
    present();
    assert(trace::display_state()==trace::window_error && first[3]==before_error);
    assert(!trace::recovery_progress(trace::display_state()));
    munmap(mapped,2*chunk);
    puts("5F BAR1 aliases, rejected leaves, physical samples, shadow writes and selector guards passed");
}
