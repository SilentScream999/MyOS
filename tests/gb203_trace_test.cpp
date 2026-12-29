#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#define STORAGE_HOST_TEST
static uint64_t g_tick_count;
static void print(char*) {}
static void task_exit() {}
static void (*on_sleep)();
static void task_sleep_ms(unsigned ms) {
    g_tick_count+=ms;
    if (on_sleep) on_sleep();
}
static auto task_create(void (*f)(),unsigned,const char*) { return f; }
static void scheduler_add_task(void (*f)()) { (void)f; }
#include "../src/drivers/gb203_trace.h"
#include "../src/drivers/gb203_monitor.h"
#include "../src/drivers/display_pacing.h"

using namespace nvidia::trace;
static uint8_t media[first+sectors][512];
static bool bad_read,fail_flush;
static unsigned writes;
static bool read_block(block_device*,uint64_t sector,void* p) {
    assert(sector<first+sectors);
    memcpy(p,media[sector],512);
    if (bad_read && sector>first) static_cast<uint8_t*>(p)[0]^=1;
    return true;
}
static bool write_block(block_device*,uint64_t sector,const void* p) {
    assert(sector>first && sector<first+sectors);
    ++writes;
    memcpy(media[sector],p,512);
    return true;
}
static void test_latency() {
    using namespace nvidia::latency;
    Capture c{};
    c.start(1000,1,1,2,true);
    auto* save=c.begin(1800,42,2);
    assert(save);
    save->write=1900;save->flush=2400;save->verify=6400;save->end=7000;save->ok=true;
    // A writer can be blocked on disk while another task owns the gate.
    c.observe(false,0,42,"RTX trace writer",1800,2100);
    c.observe(false,0,7,"Other task",2100,6000);
    c.observe(true,2,8,nullptr,2300,6000);
    c.observe(true,1,1,nullptr,5000,6250);
    c.interval(2,2000,10000,true);
    auto& r=c.rows[0];
    assert(r.frame==2 && r.usb==5000 && r.batch==1 && !r.writer && !c.late_writer);
    assert(r.compositor==1250 && r.presenter==3700 && r.waiter==2);
    assert(r.blocked==3700 && r.owner.pid==7 && r.holder.pid==7 && r.peak==3900);
    assert(!strcmp(r.owner.task,"Other task"));
    // An unfinished save overlaps only the elapsed part of the frame.
    auto* pending=c.begin(11000,42,1);
    assert(pending);
    c.observe(false,0,42,"RTX trace writer",10500,15500);
    c.observe(true,1,1,nullptr,10700,15600);
    c.observe(false,0,7,nullptr,15500,15599); // below threshold
    c.interval(3,10000,16500,true);
    auto& second=c.rows[1];
    assert(second.batch==2 && second.usb==5500 && second.writer==4500);
    assert(second.blocked==4800 && second.owner.pid==42 && c.late_writer==1);
    assert(second.waiter==1 && !second.presenter);
    c.interval(4,16500,21500,false);
    assert(c.ordinary_usb==1 && c.late_usb==2);
    pending->end=21500;pending->ok=true;
    c.interval(5,21500,30000,true);
    assert(!c.rows[2].batch && !c.rows[2].blocked && !c.rows[2].peak);
    struct Sink {
        unsigned locks=0,usb=0;
        void progress(const char*,unsigned) {}
        void checkpoint(const char* s) {
            assert(strlen(s)<120);
            if (!strncmp(s,"USB 1 ",6)) {
                assert(!strcmp(s,"USB 1 42 2 800 100 500 4000 600 ok"));++usb;
            }
            if (!strncmp(s,"Lock 2 ",7)) {
                assert(!strcmp(s,"Lock 2 9000 1 5000 1250 3700 2 0 7 3700 0 0 7 3900"));++locks;
            }
        }
    } sink;
    c.report(sink);
    assert(sink.usb==1 && sink.locks==1);
    for (unsigned i=0;i<Capture::history+1;++i)
        c.observe(false,0,42,"owner",30000+i*200,30150+i*200);
    for (unsigned i=0;i<detail_limit;++i) c.interval(i+6,30000,60000,true);
    assert(c.used==detail_limit && c.short_history);
    for (unsigned i=2;i<Capture::limit;++i) assert(c.begin(61000+i,42,1));
    assert(!c.begin(62000,42,1) && c.skipped==1);
}
int main(int argc,char** argv) {
    test_latency();
    uint32_t pixels[32]{};
    auto frame=[&] { return pause_frame((uint8_t*)pixels,32,8,4); };
    display=requested;
    assert(!frame() && display==unreadable);
    pixels[1]=1;
    display=requested;
    assert(frame() && display==held);
    release_display();
    assert(!frame() && display==matched && matching==32);
    display=requested;
    assert(frame());
    pixels[31]=2;
    release_display();
    assert(frame() && display==changed && matching==31 && frame());
    assert(!request_stop() && !stop_requested);
    display=live;
    assert(request_stop() && stop_requested);
    stop_requested=false;
    assert(!frame());
    display=frame_ready;
    assert(request_stop() && stop_requested);
    assert(frame());
    display=normal;
    assert(argc==2);
    FILE* image=fopen(argv[1],"rb");
    assert(image && fread(media,1,sizeof media,image)==sizeof media);
    fclose(image);
    block_device disk{nullptr,root_start+seed_sectors,true,read_block,write_block,
        [](block_device*){return !fail_flush;}};
    assert(valid(&disk));
    // Simulate the exact MBR publication by wy_usb_autogrow. The seed
    // policy and boot partition stay untouched after expansion.
    disk.sectors=1024*2048;
    wy_storage_p32(media[0]+470,root_start+seed_sectors);
    wy_storage_p32(media[0]+474,disk.sectors-root_start-seed_sectors);
    assert(valid(&disk));
    for (auto loc : {&media[0][470], &media[0][474], &media[0][478], &media[1][20],
                     &media[1][32], &media[1][508], &media[0][450], &media[esp][43], &media[esp+257][32],
                     &media[esp+257][58], &media[esp+257][61], &media[esp+1][4],
                     &media[esp+129][10], &media[esp+1][18], &media[esp+129][19],
                     &media[esp+1][20], &media[esp+129][30], &media[esp+1][34],
                     &media[esp+129][35], &media[esp+257][62], &media[first][0]}) {
        *loc^=1;
        assert(!begin(&disk,true) && !writes);
        *loc^=1;
    }
    assert(begin(&disk,true) && synced());
    note("Checkpoint 13");
    assert(!synced());
    auto& capture=nvidia::latency::live;
    capture.start(stall_clock(),1,1,2,false);
    assert(log.save() && synced());
    assert(log.save() && capture.batches==1);
    const auto& saved=capture.saves[0];
    assert(saved.ok && saved.start<=saved.write && saved.write<=saved.flush &&
           saved.flush<=saved.verify && saved.verify<=saved.end && saved.sectors);
    capture.active=false;
    for (unsigned i=0;i<25;++i) {
        value("RPC event",0x1001);
        assert(log.save());
    }
    log.finished=true;
    writer();
    std::string text((char*)&media[first+1],(sectors-1)*512);
    assert(text.find("Checkpoint 13")!=std::string::npos);
    assert(text.find("RPC event 0x0000000000001001")!=std::string::npos);
    assert(text.find("Trace complete")!=std::string::npos);
    // Simulate a two-minute live run. The first save must be readable
    // before shutdown and the writer must collect recovery afterwards.
    log={};
    persistent=true;
    display=live;
    assert(begin(&disk,true));
    on_sleep=[] {
        const auto age=g_tick_count-log.started;
        assert(age<=124000);
        if (age==22000) {
            std::string early((char*)&media[first+1],(sectors-1)*512);
            assert(early.find("8D live trace checkpoint")!=std::string::npos);
            assert(early.find("Trace complete")==std::string::npos);
        }
        if (age==120000) {
            publish_recovery(windowed);
            ++presents;
            ++copied;
            log.finished=true;
        }
    };
    writer();
    on_sleep=nullptr;
    text.assign((char*)&media[first+1],(sectors-1)*512);
    assert(g_tick_count-log.started==124000);
    assert(text.find("8D post-RM frame presented")!=std::string::npos);
    assert(text.find("Trace complete")!=std::string::npos && log.used<5000);
    note("test readback failure");
    bad_read=true;
    assert(!log.save());
    bad_read=false;
    fail_flush=true;
    assert(!log.save());
    fail_flush=false;
    for (unsigned i=0;i<5000;++i) note("bounded");
    assert(log.save() && log.used<=sizeof(log.data));
    // Unavailable USB logging cannot stop the integrated driver.
    display=normal;
    assert(cancel_unclaimed() && !claim_console());
    display=normal;
    assert(claim_console() && !cancel_unclaimed());
    assert(frame() && display==held && !cancel_unclaimed());
    release_display();
    assert(!frame() && display==matched);
    integrated=true;
    log.failed=true;
    assert(synced());
    // A power-action test never starts a live writer. Refuse a swapped
    // volume even when it has the same image layout and a valid policy CRC.
    log={};
    deferred=true;
    stop_requested=false;
    const auto before=writes;
    assert(begin(&disk,true) && synced() && writes==before);
    display=live;
    assert(request_stop(shutdown) && power_action==shutdown && stop_requested);
    note("17C shutdown requested while accelerated");
    publish_recovery(windowed);
    ++copied; ++presents;
    progress_logged=false;
    auto swap_volume=[]{
        media[1][40]^=1;
        wy_storage_p32(media[1]+508,wy_storage_crc(media[1],508)^0xffffffffu);
    };
    swap_volume();
    assert(valid(&disk) && !finish_deferred() && writes==before);
    swap_volume();
    media[esp+129][10]^=1;
    assert(!finish_deferred() && writes==before);
    media[esp+129][10]^=1;
    assert(finish_deferred() && writes==before+sectors-1);
    text.assign((char*)&media[first+1],(sectors-1)*512);
    assert(text.find("17C shutdown requested")!=std::string::npos);
    assert(text.find("8D post-RM frame presented")!=std::string::npos);
    assert(text.find("Trace complete, worker returned")!=std::string::npos);
    stop_requested=false;
    display=frame_ready;
    assert(request_stop(restart) && power_action==restart);
    puts("17C grown root, no live trace writes, shutdown, restart and changed volume checks passed");
    using namespace nvidia::monitor;
    constexpr auto bar=0xf800000000ULL;
    constexpr auto owns=display_pacing::owns_boot_display(1,0x2c0210de,bar,bar);
    static_assert(owns && supported(owns,true,0,256,bar,0x3faf,2560,1440,16384,32));
    static_assert(!supported(false,true,0,256,bar,0x3faf,2560,1440,16384,32));
    static_assert(!supported(owns,false,0,256,bar,0x3faf,2560,1440,16384,32));
    static_assert(!supported(owns,true,0,256,bar,0x3faf,1920,1080,16384,32));
    static_assert(!supported(owns,true,0,256,bar,0x3faf,2560,1440,10240,32));
    static_assert(!supported(owns,true,1,256,bar,0x3faf,2560,1440,16384,32));
    static_assert(!supported(owns,true,0,257,bar,0x3faf,2560,1440,16384,32));
    static_assert(sizeof(GpuInfo)==72 && sizeof(GpuSnapshot)==88);
    video_mib=0x3faf;
    GpuDisplay panel{};
    assert(!gpu.read(0,panel).accelerated && panel.video_mib==0x3faf);
    Sampler sample{};
    sample.update(5,5000,true,0,0,0,0,0);
    sample.update(1005,5000,true,200,22000,10000,1,1890);
    auto actual=gpu.read(1020,panel);
    assert(actual.accelerated && actual.device==GPU_RTX5080 && actual.timing_valid);
    assert(actual.render_us==22000 && actual.blit_us==10000 && actual.actual_mhz==1890);
    assert(panel.flips && panel.fps_tenths==2000 && panel.refresh_millihz==200000);
    sample.update(3005,5000,true,200,22000,10000,1,1890);
    assert(!gpu.read(3010,panel).clock_valid && !panel.fps_tenths);
    assert(!gpu.read(4600,panel).accelerated);
    gpu.publish({});
    assert(!gpu.read(3005,panel).accelerated && !panel.refresh_millihz);
    puts("17C boot selection, optional trace, idle clock and presentation samples passed");
    puts("GB203 trace layout, write bounds, heartbeat, barrier, flush and readback passed");
}
