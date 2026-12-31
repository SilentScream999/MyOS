#pragma once
#include "block.h"
#include "../core/stall_metrics.h"
#include "gb203_latency.h"
#include "../fs/storage_policy.h"

namespace nvidia::trace {
// The image builder allocates RTX5080.TXT first on the fixed FAT16 ESP.
// Leave sector zero of the file intact for identification on subsequent boots.
constexpr unsigned esp=2048, first=esp+289, sectors=128;
constexpr char marker[]="WyzarOS RTX 5080 Phase 17C trace v1\r\n";
// Normal boots have no trace volume. The integration test may attach
// a best-effort writer, independent of the display lifetime.
static bool integrated,deferred;
static uint8_t seed_uuid[16];
constexpr unsigned boot_sectors=256*2048,root_start=esp+boot_sectors,seed_sectors=256*2048;
static bool valid(block_device* d,uint8_t* uuid=nullptr) {
    uint8_t b[512];
    if (!d || !d->read || !d->write || !d->flush || d->sectors<root_start+seed_sectors ||
        !block_read(d,0,b) || b[510]!=85 || b[511]!=170 || b[450]!=0xef ||
        wy_storage_u32(b+454)!=esp || wy_storage_u32(b+458)!=boot_sectors ||
        b[466]!=0x83) return false;
    for (unsigned i=478;i<510;++i) if (b[i]) return false;
    // Autogrow publishes the new root after the seed. The ESP never moves.
    const uint64_t start=wy_storage_u32(b+470),count=wy_storage_u32(b+474);
    const bool seed=start==root_start && count==seed_sectors;
    const bool grown=start==root_start+seed_sectors && count>seed_sectors &&
        d->sectors<=0xffffffffULL && count==((d->sectors-start)&~7ULL);
    if ((!seed && !grown) || !block_read(d,WY_STORAGE_POLICY_LBA,b) ||
        !wy_storage_policy_valid(b) || wy_storage_u32(b+20)!=1 ||
        wy_storage_u64(b+24)!=root_start || wy_storage_u64(b+32)!=seed_sectors) return false;
    if (uuid) for (unsigned i=0;i<16;++i) uuid[i]=b[40+i];
    if (!block_read(d,esp,b) || !wy_storage_same(b+43,"WYZARBOOT  FAT16   ",19) ||
        !wy_storage_same(b+11,"\x00\x02\x10\x01\x00\x02\x00\x02",8) ||
        b[22]!=128 || b[23] || wy_storage_u32(b+32)!=boot_sectors) return false;
    if (!block_read(d,esp+257,b) || !wy_storage_same(b+32,"RTX5080 TXT",11) ||
        b[43]!=0x20 || b[52] || b[53] || b[58]!=2 || b[59] ||
        wy_storage_u32(b+60)!=sectors*512) return false;
    for (unsigned copy=0;copy<2;++copy) {
        if (!block_read(d,esp+1+128*copy,b)) return false;
        constexpr unsigned last=1+sectors/16;
        static_assert(sectors%16==0 && last<256);
        for (unsigned i=2;i<=last;++i) {
            const unsigned link=b[2*i] | (unsigned(b[2*i+1])<<8);
            if (link!=(i==last ? 0xffffu : i+1)) return false;
        }
    }
    return block_read(d,first,b) && wy_storage_same(b,marker,sizeof(marker)-1);
}

struct Log {
    block_device* disk;
    uint64_t started;
    char data[(sectors-1)*512];
    unsigned used,saved;
    bool failed,finished;
    unsigned inputs;
    // Producers publish complete, immutable lines. No USB access under IRQ guard.
    void record(const char* text,bool number=false,uint64_t value=0) {
        if (integrated && !disk) return;
        storage_irq_guard lock;
        unsigned pos=used;
        if (pos+160>sizeof(data)) return;
        auto hex=[&](uint64_t v,unsigned digits) {
            while (digits) data[pos++]="0123456789ABCDEF"[(v>>(4*--digits))&15];
        };
        hex(g_tick_count-started,8);
        data[pos++]=' ';
        for (unsigned i=0;i<120 && text[i];++i) data[pos++]=text[i];
        if (number) {
            data[pos++]=' '; data[pos++]='0'; data[pos++]='x'; hex(value,16);
        }
        data[pos++]='\r'; data[pos++]='\n';
        __atomic_store_n(&used,pos,__ATOMIC_RELEASE);
    }
    bool save(bool reset=false) {
        unsigned end=__atomic_load_n(&used,__ATOMIC_ACQUIRE);
        unsigned begin=__atomic_load_n(&saved,__ATOMIC_RELAXED);
        if (!reset && begin==end) return true;
        const unsigned lo=reset ? 0 : begin/512;
        const unsigned hi=reset ? sectors-1 : (end+511)/512;
        // The last sector may be extended by a producer while USB I/O sleeps.
        uint8_t tail[512],check[512];
        // Time the existing operations without inserting any trace writes.
        // A save still in progress when the presenter stops stays pending.
        struct Timing {
            latency::Batch* batch=nullptr;
            bool ok=false;
            explicit Timing(unsigned sectors) {
                storage_irq_guard irq;
                if (!latency::live.active) return;
                unsigned pid=~0u;
#ifndef STORAGE_HOST_TEST
                if (g_current_task) pid=g_current_task->pid;
#endif
                batch=latency::live.begin(stall_clock(),pid,sectors);
            }
            void mark(uint64_t latency::Batch::*field) {
                if (!batch) return;
                storage_irq_guard irq;
                if (latency::live.active) batch->*field=stall_clock();
            }
            ~Timing() {
                if (!batch) return;
                storage_irq_guard irq;
                if (latency::live.active) {batch->ok=ok;batch->end=stall_clock();}
            }
        } timing(hi-lo);
        storage_guard lock;
        timing.mark(&latency::Batch::write);
        for (unsigned i=lo;i<hi;++i) {
            for (unsigned j=0;j<512;++j)
                tail[j]=i*512+j<end ? data[i*512+j] : ' ';
            if (!block_write(disk,first+1+i,tail)) return false;
        }
        timing.mark(&latency::Batch::flush);
        if (!disk->flush(disk)) return false;
        timing.mark(&latency::Batch::verify);
        for (unsigned i=lo;i<hi;++i) {
            if (!block_read(disk,first+1+i,check)) return false;
            for (unsigned j=0;j<512;++j)
                if (check[j]!=(i*512+j<end ? data[i*512+j] : ' ')) return false;
        }
        timing.ok=true;
        __atomic_store_n(&saved,end,__ATOMIC_RELEASE);
        return true;
    }
};
static Log log{};
// Only the compositor reads the live surface. Send counts, never pixels, to
// the trace task. No logging or USB calls on the compositor CPU.
static unsigned frames,presents;
// The worker publishes this snapshot with the display mode. The USB writer
// observes progress without reading the framebuffer or touching GPU registers.
static unsigned resume_presents;
static bool resumed,progress_logged;
enum Display : unsigned { normal,requested,held,compare,matched,changed,unreadable,windowed,window_error,live,frame_ready,cancelled };
static unsigned copied;
static unsigned batches,partial,peak_us;
static unsigned display,matching;
static bool stop_requested,persistent;
static unsigned timed_hz;
static unsigned timed_period_us;
enum PowerAction : unsigned { manual, shutdown, restart };
static unsigned power_action;
static bool request_stop(PowerAction action=manual) {
    const auto mode=__atomic_load_n(&display,__ATOMIC_ACQUIRE);
    if (mode!=live && mode!=frame_ready) return false;
    if (action!=manual && !__atomic_load_n(&stop_requested,__ATOMIC_ACQUIRE))
        __atomic_store_n(&power_action,unsigned(action),__ATOMIC_RELEASE);
    __atomic_store_n(&stop_requested,true,__ATOMIC_RELEASE);
    return true;
}
static unsigned display_state() { return __atomic_load_n(&display,__ATOMIC_ACQUIRE); }
// Boot may release the splash on timeout only if the worker has not
// claimed the console. A cancelled worker can never proceed to device DMA.
static bool claim_console() {
    unsigned state=normal;
    return __atomic_compare_exchange_n(&display,&state,requested,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
static bool cancel_unclaimed() {
    unsigned state=normal;
    return __atomic_compare_exchange_n(&display,&state,cancelled,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
static void publish_recovery(unsigned mode) {
    resume_presents=__atomic_load_n(&presents,__ATOMIC_RELAXED);
    resumed=true;
    __atomic_store_n(&display,mode,__ATOMIC_RELEASE);
}
static bool recovery_progress(unsigned state) {
    if ((state!=matched && state!=windowed) || !resumed) return false;
    return __atomic_load_n(&presents,__ATOMIC_RELAXED)!=resume_presents &&
           (state==matched || __atomic_load_n(&copied,__ATOMIC_RELAXED)!=0);
}
static void release_display() {
    unsigned expected=held;
    __atomic_compare_exchange_n(&display,&expected,compare,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
static bool pause_frame(const volatile uint8_t* base,uint64_t pitch,uint64_t width,uint64_t height) {
    static uint32_t samples[32];
    unsigned state=display_state();
    if ((state==frame_ready && !__atomic_load_n(&persistent,__ATOMIC_ACQUIRE)) || state==held || state==changed || state==window_error) return true;
    if (state!=requested && state!=compare) return false;
    __asm__ volatile("mfence" ::: "memory");
    unsigned equal=0;
    bool varied=false;
    for (unsigned i=0;i<32;++i) {
        const auto x=width*(2*(i%8)+1)/16, y=height*(2*(i/8)+1)/8;
        uint32_t pixel=*reinterpret_cast<const volatile uint32_t*>(base+y*pitch+x*4);
        if (state==requested) samples[i]=pixel;
        if (samples[i]==pixel) ++equal;
        if (pixel!=samples[0]) varied=true;
    }
    if (state==requested) {
        return __atomic_compare_exchange_n(&display,&state,varied ? held : unreadable,false,
                                           __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE) && varied;
    }
    __atomic_store_n(&matching,equal,__ATOMIC_RELAXED);
    __atomic_store_n(&display,equal==32 ? matched : changed,__ATOMIC_RELEASE);
    return equal!=32;
}
static void note(const char* s) { log.record(s); }
static void value(const char* s,uint64_t v) { log.record(s,true,v); }
static void heartbeat() {
    value("Heartbeat, input loop iterations:",__atomic_load_n(&log.inputs,__ATOMIC_RELAXED));
    value("Compositor frames:",__atomic_load_n(&frames,__ATOMIC_RELAXED));
    value("Completed presentations:",__atomic_load_n(&presents,__ATOMIC_RELAXED));
    const unsigned state=display_state();
    value("Display state:",state);
    if (!progress_logged && recovery_progress(state)) {
        note(state==matched ? "8D post-RM frame presented via BAR1" :
                              "8D post-RM frame presented and PRAMIN writes verified");
        progress_logged=true;
    }
    if (state==changed) note("Console not verified, compositor writes suspended");
    if (state==window_error) note("PRAMIN readback failure, compositor writes suspended");
    if (state==windowed || state==window_error) {
        value("PRAMIN console dwords copied:",__atomic_load_n(&copied,__ATOMIC_RELAXED));
        value("PRAMIN write batches:",__atomic_load_n(&batches,__ATOMIC_RELAXED));
        value("Partial scans:",__atomic_load_n(&partial,__ATOMIC_RELAXED));
        value("Peak scan us:",__atomic_load_n(&peak_us,__ATOMIC_RELAXED));
    }
}
static void writer() {
#ifndef STORAGE_HOST_TEST
    // A fresh kernel stack enters directly from switch_context with IF
    // clear. Enable interrupts here, before any storage/IRQ guard, so a
    // pending USB transfer can block without giving up disk ownership.
    usb_storage_probe={g_current_task};
    uint64_t before,after;
    __asm__ volatile("pushfq; popq %0; sti; pushfq; popq %1"
                     : "=r"(before),"=r"(after) :: "memory");
    value("15A writer entry IF:",(before>>9)&1);
    value("15A writer running IF:",(after>>9)&1);
#endif
    uint64_t beat=log.started+1000,finish=0;
    bool snapshot=false;
    unsigned live_beats=0;
    for (;;) {
        const uint64_t now=g_tick_count;
        const bool done=__atomic_load_n(&log.finished,__ATOMIC_ACQUIRE);
        const bool session=__atomic_load_n(&persistent,__ATOMIC_ACQUIRE);
        if (done && session && !finish) { finish=now+4000; beat=now+(__atomic_load_n(&timed_hz,__ATOMIC_ACQUIRE) ? 1000 : 500); }
        // Leave room in the fixed trace for shutdown even after a long run.
        if (now>=beat) {
            if (!session || done || live_beats++<6) heartbeat();
            beat=now+(session && !done ? 5000 : 2000);
        }
        const bool checkpoint=session && !done && !snapshot && now-log.started>=21000;
        if (checkpoint) note("8D live trace checkpoint, F10 stops GPU presentation");
        const bool last=session ? (done && now>=finish) :
                                  now-log.started>=(done ? 21000u : 30000u);
        if (last) {
#ifndef STORAGE_HOST_TEST
            // Snapshot before the final save. Counting the final save here
            // would itself require a further write.
            value("15A writer USB transfers:",usb_storage_probe.transfers);
            value("15A writer USB poll only:",usb_storage_probe.poll_only);
            value("15A writer USB sleeps:",usb_storage_probe.sleeps);
#endif
            note(done ? "Trace complete, worker returned" : "Trace deadline, worker did not return");
        }
        if (!log.save()) {
            __atomic_store_n(&log.failed,true,__ATOMIC_RELEASE);
            print((char*)"NVIDIA USB trace write or verification failed");
            break;
        }
        if (checkpoint) {
            snapshot=true;
            print((char*)"NVIDIA RTX5080.TXT checkpoint saved - F10 to end GPU test");
        }
        if (last) { print((char*)"NVIDIA RTX5080.TXT saved"); break; }
        task_sleep_ms(50);
    }
#ifndef STORAGE_HOST_TEST
    usb_storage_probe.task=nullptr;
#endif
    task_exit();
}
static bool begin(block_device* disk,bool launch) {
    {
        storage_guard lock;
        if (!valid(disk,seed_uuid)) return false;
    }
    log.disk=disk;
    log.started=g_tick_count;
    note(launch ? "Launch selected, elapsed ms in hex" : "Prepare only, elapsed ms in hex");
    heartbeat();
    if (deferred) {
        note("17C shutdown trace in RAM, no background writer");
        return true;
    }
    if (!log.save(true)) { log.disk=nullptr; return false; }
    if (disk->flush_unsupported) note("USB cache flush unavailable, using readback");
    scheduler_add_task(task_create(writer,16,"RTX trace writer"));
    return true;
}
// The worker is the only writer in this mode. It stays marked running
// through verification so poweroff cannot race the last USB transfer.
static bool finish_deferred() {
    if (!deferred || !log.disk) return false;
    const auto start=g_tick_count;
    while (display_state()==windowed && !recovery_progress(windowed) && g_tick_count-start<1000)
        task_sleep_ms(5);
    heartbeat();
    storage_guard lock;
    uint8_t uuid[16];
    if (!valid(log.disk,uuid) || !wy_storage_same(uuid,seed_uuid,sizeof(uuid))) return false;
    note("Trace complete, worker returned");
    return log.save(true);
}
static bool synced() {
    if (integrated) return true;
    const unsigned target=__atomic_load_n(&log.used,__ATOMIC_ACQUIRE);
    const uint64_t start=g_tick_count;
    while (__atomic_load_n(&log.saved,__ATOMIC_ACQUIRE)<target) {
        if (__atomic_load_n(&log.failed,__ATOMIC_ACQUIRE) || g_tick_count-start>=2000) return false;
        task_sleep_ms(5);
    }
    return !__atomic_load_n(&log.failed,__ATOMIC_ACQUIRE);
}
}
