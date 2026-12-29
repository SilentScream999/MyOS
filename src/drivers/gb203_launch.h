#pragma once
#include "gb203_fsp.h"
#include "gb203_rm.h"
#include "gb203_trace.h"
#include "gb203_console.h"
#include "gb203_vram.h"
#include "gb203_present.h"
#include "gb203_live.h"
#include "gb203_dispatch.h"
#include "gb203_gr_run.h"
#include "gb203_scanout.h"
#include "gb203_vblank.h"
#include "gb203_cursor.h"
#include "pci_config.h"
#include "../arch/device_irq.h"

namespace nvidia::fsp {
static present::Strip strip{};
static bool prepare_methods(fw::Storage& storage) {
    auto* ptr=storage.allocate(channel::method_limit);
    const auto pa=storage.pa;
    if (!ptr || !pa || (pa&4095) || pa>(1ULL<<47)-channel::method_limit ||
        pa>UINT64_MAX-HHDM-channel::method_limit) return false;
    for (const auto& r:fw::session.allocations)
        if (pa<r.base+r.bytes && r.base<pa+channel::method_limit) return false;
    for (unsigned i=0;i<channel::method_limit;i+=4096) {
        uint64_t resolved=0;
        if (!try_virt_to_phys(HHDM+pa+i,&resolved) || resolved!=pa+i) return false;
    }
    memset(ptr,0,channel::method_limit);
    return true;
}
struct MemoryWindow {
    using UploadScope=dispatch::UploadScope;
    bar1::Access access;
    volatile uint32_t* page(uint64_t physical) {
        if ((physical&65535) || physical>=bar1::aperture || !access.select(physical>>16))
            return nullptr;
        return reinterpret_cast<volatile uint32_t*>(bar1::window);
    }
};
static bool verify_vram(rm::Trace& t,bool initialize) {
    if (initialize) bar1::map_window(true);
    MemoryWindow w;
    const bool match=vram::check(t,w,initialize);
    const bool restored=w.access.finish();
    if (initialize) bar1::map_window(false);
    trace::note(restored ? "VRAM selector restored" : "FAIL VRAM selector restore");
    trace::note(match ? "VRAM tables and test page match" : "FAIL VRAM readback");
    t.vram.verified=match && restored;
    return t.vram.verified;
}
static void report_text(const char* text) {
    trace::note(text);
    if (!trace::integrated || !trace::log.disk) print((char*)text);
}
static void report_value(const char* label,uint64_t v) {
    trace::value(label,v);
    if (!trace::integrated) gpu_log_hex(label,v);
}
// The input loop observes the deadline independently. Only the launch worker
// owns PCI and MMIO, including cleanup on timeout.
static uint64_t watchdog_deadline;
static void watchdog() {
    __atomic_add_fetch(&trace::log.inputs,1u,__ATOMIC_RELAXED);
    uint64_t until=__atomic_load_n(&watchdog_deadline,__ATOMIC_ACQUIRE);
    if (until && g_tick_count>=until &&
        __atomic_compare_exchange_n(&watchdog_deadline,&until,0,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
        report_text("NVIDIA 8D watchdog: input running, firmware worker overdue");
}
// One boot-menu-selected experiment on the desktop 5080 only. The writeable
// mappings cover FSP, GSP version, the launch doorbell and, only on
// the full-refresh trial, the window 0 PUT register.
// 16A.1 isolates the display fault. No CA7A mapping or allocation,
// no core PUT, and no hardware cursor hook in this build.
static constexpr bool enable_cursor_plane=false;
class Port {
    static constexpr uint64_t va=PCI_MMIO_VA_BASE+0x10000;
    static constexpr unsigned offsets[]={0x8f2000,0x110000,0x111000,0xad0000,0xbb0000,0x104000,0x616000,0x68a000,
                                         0xc00000,0xc1a000,0x689000,gr::FlipChannel::core_user,gr::FlipChannel::user,
                                         gr::CursorPlane::pio};
    static constexpr unsigned pages=sizeof(offsets)/sizeof(*offsets);
    static_assert(va+pages*4096<=PCI_MMIO_VA_BASE+0x1e000);
    unsigned mapped=0;
    uint8_t bus=gb203_requester>>8,dev=(gb203_requester>>3)&31,fn=gb203_requester&7;
public:
    uint64_t deadline=0;
    bool expired() const { return g_tick_count>=deadline; }
    // While DMA is live, avoid all display and disk calls on this task.
    void checkpoint(const char* text) { trace::note(text); }
    void progress(const char* text,unsigned value) { trace::value(text,value); }
    Port(uint64_t bar,bool allow_launch) {
        mapped=allow_launch && gr::selected ? (gr::full_requested?pages-unsigned(!enable_cursor_plane):pages-4) : pages-6;
        for (unsigned i=0;i<mapped;++i)
            map_page(va+4096*i,bar+offsets[i],CACHE_DISABLE|WRITE_THROUGH|NX|(allow_launch && (i<2 || i==4 || i==pages-2 || (enable_cursor_plane && i>=pages-3)) ? WRITABLE : 0));
    }
    Port(const Port&)=delete;
    // No modesets. Only the two owned queues and the two CA7A move methods.
    void cursor_rest() {
        if (g_compositor_fine_wait) g_compositor_fine_wait(80,nullptr);
    }
    void cursor_method(unsigned offset,unsigned value) {
        if (mapped!=pages || !gr::full_requested ||
            (offset!=0x208 && (offset!=0x200 || value))) return;
        *reinterpret_cast<volatile uint32_t*>(va+4096*(pages-1)+offset)=value;
        __asm__ volatile("mfence" ::: "memory");
    }
    void cursor_put(unsigned next) {
        if (mapped!=pages || !gr::full_requested || !next || next>=4096 || (next&3)) return;
        __asm__ volatile("mfence" ::: "memory");
        *reinterpret_cast<volatile uint32_t*>(va+4096*(pages-3))=next;
        __asm__ volatile("mfence" ::: "memory");
    }
    void display_put(unsigned next) {
        if (mapped<pages-1 || !gr::full_requested || !next || next>=4096 || (next&3)) return;
        __asm__ volatile("mfence" ::: "memory");
        *reinterpret_cast<volatile uint32_t*>(va+4096*(pages-2))=next;
        __asm__ volatile("mfence" ::: "memory");
    }
    void publish_version(uint32_t value) {
        *reinterpret_cast<volatile uint32_t*>(va+4096+0x80)=value;
    }
    void notify() {
        // Nouveau r535_gsp_cmdq_push publishes writePtr before ringing GSP.
        __asm__ volatile("mfence" ::: "memory");
        *reinterpret_cast<volatile uint32_t*>(va+4096+0xc00)=0;
    }
    // R570 dev_vm.h, FULL_PHYS_OFFSET + NV_VIRTUAL_FUNCTION_DOORBELL.
    uint64_t cycles() const { return rdtsc(); }
    uint64_t cycles_per_ms() const { return tsc_hz/1000; }
    void hold_strip() { task_sleep_ms(1200); }
    void doorbell(uint32_t token) {
        *reinterpret_cast<volatile uint32_t*>(va+4*4096+0x90)=token;
        __asm__ volatile("mfence" ::: "memory");
    }
    ~Port() { for (unsigned i=0;i<mapped;++i) unmap_page(va+4096*i); }
    uint32_t read(unsigned reg) const {
        for (unsigned i=0;i<mapped;++i)
            if ((reg&~4095u)==offsets[i])
                return *reinterpret_cast<const volatile uint32_t*>(va+4096*i+(reg&4095));
        return UINT32_MAX;
    }
    void write(unsigned reg,uint32_t value) {
        if (reg==port || reg==data || reg==tx_head || reg==tx_tail || reg==rx_head || reg==rx_tail)
            *reinterpret_cast<volatile uint32_t*>(va+(reg&4095))=value;
    }
    uint16_t command() const {
        return pci_cfg_read16(dma::direct.ecam,dma::direct.start,bus,dev,fn,4);
    }
    void command(uint16_t value) {
        __asm__ volatile("mfence" ::: "memory");
        pci_cfg_write16(dma::direct.ecam,dma::direct.start,bus,dev,fn,4,value);
    }
    void delay() { tsc_delay_ms(1); }
};

// Two temporary UC pages, distinct from the dynamic reader, PRAMIN
// and the permanent status mappings. The handler never changes mappings.
struct TimingPort {
    static constexpr uint64_t va=PCI_MMIO_VA_BASE+0x1e000;
    static_assert(va+8192<=bar1::control);
    static volatile uint32_t& cell(unsigned offset) {
        return *reinterpret_cast<volatile uint32_t*>(va+(offset>=0xb81000?4096:0)+(offset&4095));
    }
    unsigned read(unsigned r) { return cell(r); }
    void write(unsigned r,unsigned v) {
        using namespace gr::vb;
        if (r==latch || r==enable || r==retrigger || r==top || r==top_clear ||
            r==leaf || r==allow || r==block) cell(r)=v;
    }
};
static gr::vb::Probe timing_probe{};
static void timing_irq() {
    TimingPort port;
    timing_probe.interrupt(port,rdtsc());
}
static bool check_vblank(Port& io,bool& passed) {
    passed=false;
    using namespace gr::vb;
    // The diagnostic worker runs on the BSP. No remapped, shared or
    // previously enabled interrupt route may be borrowed for this test.
    if (cpu_local().index || !dma::direct.ecam || io.expired()) {
        io.checkpoint("12B skipped: no BSP or PCI access");
        return true;
    }
    PciConfigAccess cfg{dma::direct.ecam,dma::direct.start,uint8_t(gb203_requester>>8),
                        uint8_t((gb203_requester>>3)&31),uint8_t(gb203_requester&7)};
    SavedMsi saved{};
    if (!saved.capture(cfg)) {
        io.checkpoint("12B skipped: no idle single-message MSI route");
        return true;
    }
    TimingPort regs;
    constexpr auto flags=NX|CACHE_DISABLE|WRITE_THROUGH|WRITABLE;
    map_page(regs.va,gb203_bar0+0x611000,flags);
    map_page(regs.va+4096,gb203_bar0+0xb81000,flags);
    io.progress("12B top enable before:",regs.read(top));
    io.progress("12B DISP subtree low enable:",regs.read(allow-4));
    io.progress("12B DISP subtree high enable:",regs.read(allow));
    io.progress("12B DISP_LOW leaf before:",regs.read(leaf));
    bool restored=true,valid=false;
    const auto vector=Probe::idle(regs)?device_irq::allocate(timing_irq):0;
    if (vector) {
        // Same CPU services and tears down this vector. On return late
        // messages see armed=0 and never access the temporary mappings.
        storage_irq_guard guard;
        pci_msi::Route route{};
        if (route.enable(cfg,saved.cap,device_irq::destination,vector)) {
            __asm__ volatile("sti" ::: "memory");
            valid=timing_probe.measure(regs,io,gr::armed.period);
            __asm__ volatile("cli" ::: "memory");
        }
        route.disable(cfg);
        restored=saved.restore(cfg) && Probe::idle(regs);
    }
    unmap_page(regs.va+4096);
    unmap_page(regs.va);
    io.progress("12B allocated CPU vector:",vector);
    io.progress("12B VBlank interrupts:",timing_probe.count);
    io.progress("12B unexpected interrupts:",timing_probe.stray);
    if (timing_probe.count==samples)
        io.progress("12B mean period us:",(timing_probe.when[samples-1]-timing_probe.when[0])/
                    ((samples-1)*(io.cycles_per_ms()/1000)));
    if (!restored) io.checkpoint("12B IRQ restore failed, stopping session");
    else if (valid) io.checkpoint("12B VBlank cadence passed, route restored");
    else io.checkpoint("12B unavailable or timing unverified, retaining raster waits");
    passed=valid && restored;
    return restored;
}

static const char* outcome(Result r) {
    switch (r) {
    case Result::not_ready: return "FSP queue, PCI or GSP state unsuitable; no writes";
    case Result::master_failed: return "PCI bus master readback failed";
    case Result::reply_timeout: return "FSP response timeout";
    case Result::reply_size: return "FSP response bounds invalid";
    case Result::reply_header: return "FSP response header invalid";
    case Result::rejected: return "FSP rejected boot request";
    case Result::mailbox_error: return "GSP mailbox reported an error";
    case Result::startup_timeout: return "GSP startup timeout";
    case Result::read_error: return "FSP or GSP register unavailable";
    case Result::active: return "FSP accepted boot; GSP CPU observed active";
    }
    return "Unknown FSP state";
}

static bool revalidate() {
    const auto& s=fw::session;
    if (!fw::retained_valid()) return false;
    // Verify the backing files again immediately before this one-shot request.
    constexpr unsigned offsets[]={0x244,108,64};
    fw::Blob files[3]{};
    for (unsigned i=0;i<3;++i) {
        const auto a=s.allocations[i];
        const unsigned pad=4096-offsets[i];
        if (a.bytes<pad+fw::assets[i].size) return false;
        files[i]={reinterpret_cast<const uint8_t*>(HHDM+a.base+pad),fw::assets[i].size};
        if (!files[i].matches(fw::assets[i])) return false;
    }
    fw::Layout l{};
    return l.parse(files[0],files[1],files[2]) && l.fmc.p==s.layout.fmc.p &&
        l.loader.p==s.layout.loader.p && l.image.p==s.layout.image.p &&
        l.hash.p==s.layout.hash.p && l.key.p==s.layout.key.p && l.signature.p==s.layout.signature.p;
}

// Give the compositor time to present each checkpoint before the next access.
// During DMA, the worker uses only trace checkpoints and holds the compositor.
static void step(const char* text) {
    report_text(text);
    if (!gr::full_requested) task_sleep_ms(80);
}
static void launch(volatile MCFGHeader* mcfg,unsigned entries,bool allow_launch) {
    static bool attempted=false;
    if (attempted) return;
    attempted=true;
    step("NVIDIA 8D [01] checking scanout and firmware hashes");
    if (!display_pacing::owns_boot_display(gb203_count,gb203_pci_id,gb203_bar1,gb203_surface.physical) ||
        g_gpu_present_hook || gb203_segment ||
        gb203_requester!=0x100 || gb203_video_mib!=0x3faf ||
        !gb203_surface.bytes || gb203_surface.bytes>0x4000000 ||
        !revalidate()) {
        bar1::layout();
        report_text("NVIDIA Phase 17C skipped: desktop hardware, scanout or firmware precondition");
        return;
    }
    step("NVIDIA 8D [02] inspecting DMA mappings");
    dma::inspect(mcfg,entries);
    if (!dma::direct.ecam || !fw::retained_valid()) {
        report_text("NVIDIA Phase 17C skipped: direct DMA prerequisites unconfirmed");
        return;
    }
    auto cfg=[](unsigned off) {
        return pci_cfg_read32(dma::direct.ecam,dma::direct.start,1,0,0,off);
    };
    step("NVIDIA 8D [03] checking PCI identity and power");
    const uint32_t command=cfg(4);
    if (cfg(0)!=gb203_pci_id || cfg(8)!=0x030000a1 || uint16_t(command)!=3 ||
        !powered_on(cfg,command) || cfg(0x10)!=gb203_bar0 ||
        ((uint64_t(cfg(0x18))<<32)|(cfg(0x14)&~15u))!=gb203_bar1) {
        report_text("NVIDIA Phase 17C skipped: PCI identity or BARs changed");
        return;
    }
    {
        step("NVIDIA 8D [04] checking BAR0 identity");
        Bar0Reader mmio(gb203_bar0);
        if (mmio(0)!=0x1b3000a1 || mmio(0x1183a4)!=gb203_video_mib) {
            report_text("NVIDIA Phase 17C skipped: GPU identity changed"); return;
        }
    }
    auto& s=fw::session;
    step("NVIDIA 8D [05] building FSP request in RAM");
    Packet p{};
    if (!build(p,s.map,s.layout)) {
        report_text("NVIDIA Phase 17C skipped: invalid packet"); return;
    }
    step("NVIDIA 8D [06] mapping FSP and reading queue pointers");
    Port io(gb203_bar0,allow_launch);
    report_value("NVIDIA FSP command head:",io.read(tx_head));
    report_value("NVIDIA FSP command tail:",io.read(tx_tail));
    report_value("NVIDIA FSP reply head:",io.read(rx_head));
    report_value("NVIDIA FSP reply tail:",io.read(rx_tail));
    report_text("NVIDIA 8D [07] sleeping for 150 ms");
    task_sleep_ms(150);
    step("NVIDIA 8D [08] awake, reading IOMMU control");
    dma::Reader iommu;
    uint64_t ctl;
    if (!iommu.reg(dma::direct.iommu+0x18,ctl) || (ctl&(1ULL|(1ULL<<40)))) {
        report_text("NVIDIA Phase 17C skipped: IOMMU control changed"); return;
    }
    step("NVIDIA 8D [09] reading PCI BAR3");
    const uint32_t low=cfg(0x1c), high=cfg(0x20);
    const uint64_t bar3=(uint64_t(high)<<32)|(low&~15u);
    step("NVIDIA 8D [10] reading subsystem ID and revision");
    const auto subsystem=cfg(0x2c), revision=cfg(8)&255;
    step("NVIDIA 8D [11] staging RM commands in RAM");
    auto& block=*reinterpret_cast<fw::BootBlock*>(HHDM+s.map.block.base);
    if ((low&7)!=4 || bar3!=0xfc00000000ULL ||
        !rm::stage(block,{gb203_bar0,gb203_bar1,bar3,gb203_requester,gb203_pci_id,
                          subsystem,revision,gb203_surface.bytes})) {
        report_text("NVIDIA Phase 17C skipped: PCI resources or RM queues invalid");
        return;
    }
    report_value("NVIDIA console reservation bytes:",(gb203_surface.bytes+65535)&~65535ULL);
    step("NVIDIA 8D [12] queues staged, checking FSP readiness");
    if (!allow_launch) {
        const auto old=io.command();
        const bool ok=old==3 && ready(io,old);
        block.command.header.write=0;
        if (!ok) {
            report_text("NVIDIA 8D PREP STOP: PCI or FSP not ready");
            return;
        }
    }
    step(allow_launch ? "NVIDIA 8D [13] launch selected, final DMA checks" :
                        "NVIDIA 8D [13] BAR1 and physical VRAM comparison, no DMA");
    if (!trace::synced()) {
        block.command.header.write=0;
        report_text("NVIDIA trace unavailable, stopped before DMA");
        return;
    }
    trace::note("Checkpoint 13 saved, waiting for compositor frame boundary");
    if (!trace::claim_console()) {
        block.command.header.write=0;
        report_text("NVIDIA 17C boot handoff cancelled before DMA");
        return;
    }
    const uint64_t frame_start=g_tick_count;
    while (trace::display_state()==trace::requested && g_tick_count-frame_start<500)
        task_sleep_ms(2);
    if (trace::display_state()!=trace::held) {
        trace::note(trace::display_state()==trace::unreadable ?
                    "FAIL uniform 32-pixel compositor baseline" : "FAIL compositor hold timeout");
        bar1::layout();
        __atomic_store_n(&trace::display,trace::normal,__ATOMIC_RELEASE);
        block.command.header.write=0;
        report_text("NVIDIA stopped before DMA: no stable BAR1 baseline");
        return;
    }
    const auto held_at=g_tick_count;
    const auto held_cycles=io.cycles();
    trace::note("Compositor held, BAR1 baseline sampled");
    const bool verified=bar1::before();
    unsigned period_us=0;
    gr::Raster measured{};
    if (verified && bar1::baseline.padded && (gr::selected || !allow_launch)) {
        Bar0Reader heads(gb203_bar0);
        io.deadline=g_tick_count+500;
        period_us=gr::timing(heads,io,&measured);
        if (gr::selected && period_us) {
            gr::armed=measured;
            gr::inspect_display(heads,io);
        }
    }
    if (!allow_launch || !verified) {
        block.command.header.write=0;
        trace::release_display();
        report_text(verified ? "NVIDIA 8D PREP PASS: 1440 physical VRAM matches, no DMA" :
                               "NVIDIA 8D stopped before DMA: console check failed, see RTX5080.TXT");
        return;
    }
    if (!trace::synced()) {
        block.command.header.write=0;
        trace::release_display();
        report_text("NVIDIA 8D stopped before DMA: USB trace sync failed after console checks");
        return;
    }
    if (gr::selected && (!period_us || (!gr::full_requested && !measured.bands()))) {
        block.command.header.write=0;
        trace::release_display();
        report_text("14A skipped before DMA: unsupported or unstable head zero timing");
        return;
    }
    if (!bar1::baseline.padded || (!gr::selected && !strip.capture(static_cast<const volatile uint32_t*>(fb->address),
            fb->width,fb->height,fb->pitch,fb->bpp))) {
        block.command.header.write=0;
        trace::release_display();
        report_text("8D stopped before DMA: expected 2560x1440 padded console");
        return;
    }
    fw::Storage front,back,mailbox,underlay;
    const auto host_bytes=bar1::console;
    auto* dest=front.allocate(host_bytes);
    auto* last=back.allocate(host_bytes);
    const auto dma_bytes=bar1::console*(gr::selected ? 2u : 1u);
    auto* snapshot=mailbox.allocate(dma_bytes+(gr::selected ? vram::span : 0));
    auto* backdrop=gr::selected ? underlay.allocate(host_bytes) : nullptr;
    if (backdrop) memset(backdrop,0,host_bytes);
    uint64_t snapshot_pa=0;
    if (gr::selected && snapshot) {
        static_assert(bar1::console==vram::console_end);
        snapshot_pa=(mailbox.pa+vram::span-1)&~(vram::span-1);
        if (!vram::valid_snapshot(snapshot_pa) || snapshot_pa<mailbox.pa ||
            snapshot_pa>UINT64_MAX-HHDM-dma_bytes) snapshot=nullptr;
        else {
            snapshot+=snapshot_pa-mailbox.pa;
            for (unsigned i=0;i<dma_bytes;i+=4096) {
                uint64_t pa=0;
                if (!try_virt_to_phys(uint64_t(snapshot+i),&pa) || pa!=snapshot_pa+i) {
                    snapshot=nullptr;
                    break;
                }
            }
            if (snapshot) memset(snapshot,0,dma_bytes);
        }
    }
    if (!dest || !last || !snapshot || (gr::selected && !backdrop)) {
        trace::release_display();
        block.command.header.write=0;
        report_text("8D stopped before DMA: shadow allocation failed");
        return;
    }
    bool started=false,passed=false,selector_ok=true;
    live::Desktop desktop{};
    fw::Storage methods,golden_methods,copy_methods;
    gr::Motion motion{};
    motion.private_preview=gr::full_requested;
    if (trace::integrated && motion.private_preview) {
        motion.splash=reinterpret_cast<const uint32_t*>(g_master_backbuffer);
        trace::note("17C sampled private gradients, frozen splash in RAM");
    } else if (gr::selected) trace::note("17C exhaustive gradient and scanout readback");
    gr::Plan plan{};
    gr::DisplayRoutes routes{};
    bool origin_known=true;
    if (!prepare_methods(methods) || (gr::selected && (!prepare_methods(golden_methods) || !prepare_methods(copy_methods)))) {
        trace::release_display();
        block.command.header.write=0;
        report_text("8D stopped before DMA: fault buffer allocation or mapping failed");
        return;
    }
    // Two independent 4 KiB queues backed by one boot-lifetime allocation.
    // Both pages become pinned before the first address is given to RM.
    fw::Storage display_storage;
    gr::FlipChannel::HostPush display_queue{},core_queue{};
    if (gr::selected && gr::full_requested) {
        constexpr auto bytes=gr::FlipChannel::ring_bytes;
        auto* page=display_storage.allocate(2*bytes);
        const auto pa=display_storage.pa;
        gr::FlipChannel::HostPush host{pa,reinterpret_cast<uint32_t*>(page)};
        gr::FlipChannel::HostPush core{pa+bytes,page?reinterpret_cast<uint32_t*>(page+bytes):nullptr};
        bool valid=host.valid() && core.valid() && pa<=UINT64_MAX-HHDM-2*bytes &&
                   display_storage.count==2 && host.mapped(try_virt_to_phys) && core.mapped(try_virt_to_phys);
        auto overlaps=[&](uint64_t base,uint64_t length) {
            return pa<base+length && base<pa+2*bytes;
        };
        for (const auto& region:fw::session.allocations)
            if (overlaps(region.base,region.bytes)) valid=false;
        const fw::Storage* others[]={&front,&back,&mailbox,&underlay,&methods,&golden_methods,&copy_methods};
        for (const auto* storage:others)
            if (overlaps(storage->pa,storage->count*4096)) valid=false;
        if (valid) { display_queue=host; core_queue=core; }
        else io.checkpoint("15A no verified host queue pair, native flips disabled");
    }
    const auto until=__atomic_load_n(&watchdog_deadline,__ATOMIC_ACQUIRE);
    if (!until || g_tick_count>=until || !iommu.reg(dma::direct.iommu+0x18,ctl) ||
        (ctl&(1ULL|(1ULL<<40))) || io.command()!=3) {
        trace::release_display();
        block.command.header.write=0;
        report_text("NVIDIA 8D stopped before DMA: timeout or changed device state");
        return;
    }
    nvidia::trace::note("DMA prerequisites passed, checking FSP and PCI");
    auto& trace=rm::session;
    rm::State session_result=rm::State::idle;
    const auto hard_stop=g_tick_count+18000;
    io.deadline=g_tick_count+5000;
    __atomic_store_n(&watchdog_deadline,hard_stop+250,__ATOMIC_RELEASE);
    s.owner=fw::Ownership::device_owned;
    const Report r=run(io,p,[&] {
        io.checkpoint("NVIDIA 8D GSP active; publishing app version");
        io.publish_version(s.layout.app_version);
        io.checkpoint("NVIDIA 8D polling RM reply queue");
        const auto end=g_tick_count+2000;
        if (end<io.deadline) io.deadline=end;
        trace.state=rm::poll(block,io,trace);
        if (trace.state!=rm::State::ready) return;
        io.checkpoint("GSP_INIT_DONE received, starting bounded RM session");
        io.deadline=hard_stop;
        // Keep the three ordered replies required by the RM state machine.
        // Native mode drains unsolicited events between replies without the
        // diagnostic soak. Other launch entries retain the comparison timing.
        const auto queries_started=g_tick_count;
        for (unsigned i=0;i<3;++i) {
            if (i) {
                const auto next=g_tick_count+(gr::full_requested ? 0 : 2000);
                do {
                    session_result=rm::poll(block,io,trace,true);
                    if (session_result!=rm::State::drained || io.expired()) return;
                    if (g_tick_count>=next) break;
                    task_sleep_ms(10);
                } while (g_tick_count<next);
            }
            io.progress("GET_GSP_STATIC_INFO request:",i+1);
            session_result=rm::query(block,io,trace);
            if (session_result!=rm::State::answered) return;
            io.progress("GET_GSP_STATIC_INFO replies:",trace.replies);
            if (!i) {
                nvidia::trace::value("RM BAR1 PDE base:",trace.info.bar1);
                nvidia::trace::value("RM BAR2 PDE base:",trace.info.bar2);
                nvidia::trace::value("RM framebuffer bytes:",trace.info.bytes);
                io.progress("RM framebuffer regions:",trace.info.regions);
                io.progress("RM memory bus width:",trace.info.width);
                io.progress("RM UEFI GPU:",trace.info.uefi);
                nvidia::trace::value("RM non-WPR heap offset:",trace.info.non_wpr);
                nvidia::trace::value("RM FRTS offset:",trace.info.frts);
            }
        }
        io.progress("16A three RM queries ms:",g_tick_count-queries_started);
        constexpr const char* steps[]={"8D [14] allocating NV01_ROOT",
            "8D [15] allocating NV01_DEVICE_0","8D [16] allocating NV20_SUBDEVICE_0"};
        constexpr const char* labels[]={"RM client handle:","RM device handle:","RM subdevice handle:"};
        static_assert(sizeof(steps)/sizeof(*steps)==rm::levels);
        for (unsigned i=0;i<rm::levels;++i) {
            io.checkpoint(steps[i]);
            session_result=rm::allocate_next(block,io,trace);
            io.progress("RM allocation status:",trace.alloc_status);
            if (session_result!=rm::State::answered) return;
            io.progress(labels[i],trace.handles[i]);
            session_result=rm::query(block,io,trace);
            if (session_result!=rm::State::answered) return;
            io.progress("RM queue verified after handle:",trace.handles[i]);
        }
        io.checkpoint("8D [17] reading RM capabilities");
        auto& c=trace.caps;
        for (unsigned i=0;i<rm::control_count;++i) {
            io.progress("RM control command:",rm::controls[i].cmd);
            session_result=rm::discover(block,io,trace);
            io.progress("RM control status:",c.status);
            if (session_result!=rm::State::answered) return;
            if (c.status) continue;
            if (i==0) {
                io.progress("GPU architecture:",c.arch);
                io.progress("GPU implementation:",c.impl);
                io.progress("GPU revision:",c.revision);
                io.progress("GPU subrevision:",c.subrevision);
            } else if (i==1) {
                io.progress("Engine count:",c.engines);
                for (unsigned j=0;j<c.engines;++j) {
                    const auto id=c.engine[j];
                    const bool copy=(id>=9 && id<=0x12) || (id>=0x34 && id<=0x3d);
                    io.progress(id==1 ? "Graphics engine:" : copy ? "Copy engine:" : "Engine ID:",id);
                }
            } else if (i==2) {
                io.progress("FB partitions:",c.memory[0]);
                io.progress("FB RAM KiB:",c.memory[1]);
                io.progress("FB bus width:",c.memory[2]);
                io.progress("FB RAM type:",c.memory[3]);
            } else {
                io.progress("Class count:",c.classes);
                // Keep the timing and shutdown lines within the USB trace.
                bool compact=true;
                for (unsigned j=0;j<c.classes;++j) if (c.oclass[j]>65535) compact=false;
                const unsigned group=compact?4:2;
                for (unsigned j=0;j<c.classes;j+=group) {
                    uint64_t ids=0;
                    for (unsigned k=0;k<group;++k)
                        ids=(ids<<(64/group)) | (j+k<c.classes ? c.oclass[j+k] : 0);
                    nvidia::trace::value(compact?"Classes x4:":"Class pair:",ids);
                }
            }
        }
        // Classify only the validated RM replies. No graphics or compute
        // object is allocated, bound, scheduled or submitted here.
        const auto discovery=live::discover(c);
        io.progress("9A GR engine advertised:",discovery.graphics);
        io.progress("9A BLACKWELL_B CE97 advertised:",discovery.three_d);
        io.progress("9A BLACKWELL_COMPUTE_B CEC0 advertised:",discovery.compute);
        io.checkpoint(discovery.graphics && discovery.three_d && discovery.compute ?
                      "9A discovery complete, graphics and compute advertised" :
                      "9A discovery incomplete, CE test independent");
        io.checkpoint("8D [18] checking VRAM ownership and VASPACE support");
        for (unsigned j=0;j<trace.info.regions;++j) {
            const auto& region=trace.info.region[j];
            io.progress("Region compressed and ISO flags:",region.compressed|(unsigned(region.iso)<<8));
        }
        if (!vram::reserve(trace)) {
            io.checkpoint("8D SKIP: unsupported memory map or capabilities");
            return;
        }
        if (gr::selected) {
            if (!discovery.graphics || !discovery.three_d || !discovery.compute) {
                io.checkpoint("9A missing GR or shader classes");
                return;
            }
            bool group=false,fifo=false;
            for (unsigned k=0;k<c.classes;++k) {
                group|=c.oclass[k]==0xa06c;
                fifo|=c.oclass[k]==0xca6f;
            }
            if (!group || !fifo) { io.checkpoint("9A missing group or channel class"); return; }
            trace.graphics.isolated=true;
            trace.vram.snapshot_pa=snapshot_pa;
            trace.vram.scan_pair=gr::full_requested && gr::display_classes(trace.caps) &&
                gr::scratch+(1u<<28)+gr::span<=vram::layer_base(trace.vram.root,0);
            // Retain the mapped host pages even on an uncertain RM reply.
            mailbox.pa=0;
            io.checkpoint("15A verified and pinned read-only DMA snapshot");
            // R570 ctrl2080perf.h NV2080_CTRL_CMD_PERF_GET_CURRENT_PSTATE.
            // Query before channel creation. A firmware refusal is optional,
            // but an uncertain transport cannot safely reuse this ring.
            session_result=gr::rpc(block,io,trace,gr::ctrl(rm::subdevice_id,0x20802068,4),[](uint8_t*){});
            if (session_result!=rm::State::answered) return;
            if (trace.graphics.status) io.progress("11A P-state unavailable, RM status:",trace.graphics.status);
            else io.progress("11A pre-dispatch P-state raw:",rm::load(trace.graphics.response));
            session_result=gr::rpc(block,io,trace,gr::ctrl(rm::subdevice_id,gr::irq_query,gr::irq_bytes),[](uint8_t*){});
            if (session_result!=rm::State::answered) return;
            if (trace.graphics.status) io.progress("15A IRQ query declined:",trace.graphics.status);
            else if (!routes.decode(trace.graphics.response,gr::irq_bytes)) io.checkpoint("15A IRQ table invalid");
            else routes.report(io);
            io.checkpoint("9A querying GR context buffers");
            session_result=gr::rpc(block,io,trace,gr::ctrl(rm::subdevice_id,gr::query,1664),[](uint8_t*){});
            if (session_result!=rm::State::answered || trace.graphics.status) return;
            for (const auto& b:plan.buf) {
                nvidia::trace::value("9A context index / bytes:",(uint64_t(b.index)<<32) |
                    rm::load(trace.graphics.response+b.index*8));
            }
            if (!plan.build(trace.graphics.response)) {
                io.checkpoint("9A rejected context layout");
                return;
            }
            io.progress("9A reserved context bytes:",plan.used);
            bar1::map_window(true);
            MemoryWindow window;
            const bool staged=plan.stage(window,io,trace);
            selector_ok=window.access.finish();
            bar1::map_window(false);
            if (!staged || !selector_ok) {
                io.checkpoint("9A context staging failed");
                return;
            }
            io.checkpoint("9A private context and local memory tables verified");
        }
        auto& m=trace.vram;
        nvidia::trace::value("Private page directory physical:",m.root);
        nvidia::trace::value("VRAM buffer physical:",m.root+vram::span);
        nvidia::trace::value("VRAM buffer GPU VA:",vram::va);
        nvidia::trace::value("Channel state physical:",m.root-2*vram::span);
        nvidia::trace::value("GPFIFO GPU VA:",vram::fifo_va);
        nvidia::trace::value("Pushbuffer GPU VA:",vram::push_va);
        if (io.expired() || !verify_vram(trace,true)) {
            session_result=rm::State::failed;
            return;
        }
        m.prepared=true;
        constexpr const char* tasks[]={"8D [19] allocating FERMI_VASPACE_A",
            "8D [20] copying RM reserved PDEs","8D [21] installing private directory"};
        for (unsigned j=0;j<3;++j) {
            io.checkpoint(tasks[j]);
            session_result=vram::submit(block,io,trace);
            io.progress("VASPACE status:",m.status);
            if (session_result!=rm::State::answered || m.status) return;
            if (!verify_vram(trace,false)) {
                session_result=rm::State::failed;
                return;
            }
        }
        Bar0Reader bar(gb203_bar0);
        if (gr::selected) {
            gr::StatusReader<Port,Bar0Reader> status{io,bar};
            namespace disp=nvidia::trace;
            auto safe=[&] {
                const unsigned state=disp::display_state();
                return (state==disp::held || (started && state==disp::frame_ready)) &&
                       g_tick_count+1500<io.deadline && io.command()==7 &&
                       iommu.reg(dma::direct.iommu+0x18,ctl) && !(ctl&(1ULL|(1ULL<<40)));
            };
            const auto bootstrap=golden_methods.pa,user=methods.pa;
            golden_methods.pa=methods.pa=0; // retain both through uncertain replies
            bar1::map_window(true);
            MemoryWindow window;
            auto animate=[&](auto call,unsigned bell,channel::ChannelSamples& samples) {
                if (!bar1::compatible(trace.info) ||
                    bar1::physical_matches(window.access)!=bar1::blocks*4) return false;
                const auto copy_pa=copy_methods.pa;
                copy_methods.pa=0;
                auto live_session=[&](auto ready) {
                    if (!ready() || motion.count!=vram::frames || motion.dirty==motion.private_preview ||
                        !motion.check_gradient(window,io,trace.vram.root,reinterpret_cast<uint32_t*>(dest),true) ||
                        !ready() || !disp::synced()) return false;
                    io.checkpoint("10A preflight passed, GR and CE4 remain scheduled");
                    gr::Desktop live{};
                    gr::CursorPlane cursor{};
                    damage::Pointer painted{};
                    static_assert(CURSOR_SPRITE_SIZE==32 && CURSOR_SPRITE_ORIGIN==12);
                    auto paint_cursor=[&](damage::Pointer p) {
                        // wm_cursor_sprite has a shared scratch image. Generate the
                        // immutable source independently before changing PRAMIN.
                        static uint32_t pixels[1024];
                        for (int y=0;y<32;++y) for (int x=0;x<32;++x)
                            pixels[y*32+x]=wm_cursor_color(p.edges,x-12,y-12,p.buttons);
                        if (!ready() || !cursor.paint(live.flips,window,io,pixels)) return false;
                        painted=p;
                        return true;
                    };
                    // A single hardware session owns this buffer. Keep it off the task stack.
                    static gr::GapLog gap_log{};
                    gap_log.used=0;
                    const bool detailed=!disp::integrated || (disp::log.disk && !disp::deferred);
                    const bool tracing=disp::log.disk!=nullptr;
                    live.pace.detail=tracing ? &gap_log : nullptr;
                    struct Head {
                        using WaitScope=dispatch::UploadScope;
                        Port& port;
                        gr::Delays& delays;
                        bool released=false;
                        void release_snapshot() {
                            released=true;
                            __atomic_store_n(&disp::display,disp::live,__ATOMIC_RELEASE);
                        }
                        bool queued_successor() const {
                            return !__atomic_load_n(&disp::stop_requested,__ATOMIC_ACQUIRE) &&
                                   disp::display_state()==disp::frame_ready && !damage::events.quiet && damage::queued_rain.valid();
                        }
                        // Take the existing snapshot IPI only until shortly
                        // before blank. An absent producer cannot delay retirement
                        // into the following refresh or stall F10.
                        bool successor(unsigned y) {
                            const auto& timing=gr::armed;
                            if (y<20 || y>=timing.blank_start()) return false;
                            const auto start=port.cycles();
                            const auto rate=port.cycles_per_ms();
                            if (rate<1000 || rate>100000000) return false;
                            const unsigned remaining=(timing.blank_start()-y)*timing.period/timing.lines();
                            if (remaining<=304) return false;
                            const unsigned budget=remaining-304;
                            for (unsigned attempt=0;attempt<20;++attempt) {
                                if (__atomic_load_n(&disp::stop_requested,__ATOMIC_ACQUIRE)) break;
                                const auto age=(port.cycles()-start)*1000/rate;
                                if (age+20>=budget) break;
                                if (disp::display_state()==disp::frame_ready)
                                    return !damage::events.quiet && damage::queued_rain.valid();
                                const unsigned left=budget-age;
                                if (!dispatch::wait_for_frame(false,left<1000 ? left : 1000)) break;
                            }
                            return false;
                        }
                        void sleep(unsigned ms) {
                            const auto start=port.cycles();
                            task_sleep_ms(ms);
                            delays.coarse((port.cycles()-start)/(port.cycles_per_ms()/1000),ms*1000);
                        }
                        bool rest(unsigned us) {
                            CompositorSleepTrace wake{};
                            if (!g_compositor_fine_wait || !g_compositor_fine_wait(us,&wake)) return false;
                            if (wake.fine) delays.fine(wake.deadline_tsc,wake.ready,wake.resumed,port.cycles_per_ms()/1000);
                            return true;
                        }
                        unsigned operator()(unsigned reg) { return port.read(reg); }
                    } head{io,live.pace.frame};
                    if (!gr::mode(head) || !ready()) return false;
                    live.gr_bell=bell;
                    gr::inspect_display(bar,io);
                    if (!live.stage_back(window,io,head,ready,trace.vram.root)) return false;
                    if (gr::full_requested) {
                        // The screen remains on the firmware desktop throughout
                        // the private tests. Preserve that capture in the pinned
                        // host snapshot until the entire A/B trial has retired.
                        auto* boot=reinterpret_cast<uint32_t*>(snapshot);
                        const auto* saved=reinterpret_cast<const uint32_t*>(last);
                        for (unsigned y=0;y<gr::frame_height;++y)
                            __builtin_memcpy(boot+y*gr::frame_stride,saved+y*gr::frame_width,gr::frame_width*4);
                        io.progress("12A display/core/window classes:",gr::display_classes(trace.caps));
                        const bool display_ok=gr::display_ready(bar,io,routes);
                        bool cadence=false;
                        if (display_ok && gr::display_classes(trace.caps)) {
                            if (!ready() || !check_vblank(io,cadence) || !ready() || !gr::mode(head)) return false;
                        } else io.checkpoint("12B skipped: display routing or ownership unknown");
                        if (trace.vram.scan_pair) {
                            if (!gr::stage_pair(live,window,io,head,ready,trace,boot)) {
                                io.checkpoint("12C private copy or sample failure, stopping session");
                                return false;
                            }
                        } else io.checkpoint("12C unavailable, retaining existing presentation");
                        bool common=false;
                        for (unsigned i=0;i<trace.caps.classes;++i) common|=trace.caps.oclass[i]==0x73;
                        auto& flip=live.flips;
                        bool pinned=false;
                        auto pin_queue=[&](const gr::FlipChannel::HostPush& host) {
                            const auto& expected=pinned ? display_queue : core_queue;
                            if (host.pa!=expected.pa || host.words!=expected.words ||
                                (!pinned && display_storage.pa!=display_queue.pa) ||
                                !core_queue.mapped(try_virt_to_phys) ||
                                !display_queue.mapped(try_virt_to_phys) || !ready()) return false;
                            display_storage.pa=0; // retain even after failed or lost replies
                            pinned=true;
                            return true;
                        };
                        const bool trial=trace.vram.scan_pair && cadence && common && display_queue.valid() &&
                                         disp::synced() && ready();
                        if (trial && flip.acquire(window,io,trace,call,display_queue,core_queue,pin_queue)) {
                            // Prove this new DMA queue and its notifier with the
                            // firmware surface before requesting any address change.
                            io.checkpoint("15A testing notifier on original, then A, B and original");
                            const bool verified=disp::synced() && ready() &&
                                flip.post(window,io,gr::FlipChannel::original) &&
                                flip.retire(window,io,head,false) &&
                                flip.verify_origin(window,io,head,ready,boot);
                            const bool tested=verified && disp::synced() &&
                                ready() && flip.post(window,io,0) && flip.retire(window,io,head,false) &&
                                ready() && flip.post(window,io,1) && flip.retire(window,io,head,false);
                            origin_known=flip.restore(window,io,head);
                            if (!origin_known || !tested || !ready()) {
                                io.checkpoint("12D flip trial failed, stopping before live presentation");
                                return false;
                            }
                            flip.active=true;
                            io.checkpoint("12D confirmed A, B and origin, enabling asynchronous presentation");
                        } else {
                            if (flip.requested)
                                origin_known=flip.verify_fallback(window,io,head,trace,call,ready,boot);
                            if (!origin_known || trace.graphics.pending || flip.owned || !ready() || !gr::mode(head)) {
                                io.checkpoint("12D uncertain channel state, stopping before presentation");
                                return false;
                            }
                            if (!measured.bands()) {
                                io.checkpoint("14A native flip verification required for this mode, stopping");
                                return false;
                            }
                            io.checkpoint("12D native flips unavailable, using measured band copies");
                        }
                    }
                    damage::events={};
                    if constexpr (!enable_cursor_plane) {
                        io.checkpoint("16A.1 software cursor selected, CA7A and core PUT disabled");
                    } else if (live.flips.active && !g_hw_cursor_update) {
                        io.checkpoint("15B checking cursor plane after verified origin");
                        const bool acquired=cursor.acquire(live.flips,io,bar,trace,call);
                        if (trace.graphics.pending || trace.requests!=trace.replies || !ready()) {
                            io.checkpoint("15B cursor ownership unresolved, stopping");
                            return false;
                        }
                        const damage::Pointer initial{g_mouse_x,g_mouse_y,0,0};
                        if (acquired && cursor.move(io,initial.x,initial.y) && paint_cursor(initial)) {
                            io.checkpoint("15B CA7A hardware cursor active");
                        } else {
                            if (!cursor.stop(live.flips,io) || !live.flips.idle(io) ||
                                !live.flips.head_ok(io)) return false;
                            io.checkpoint("15B software cursor fallback");
                        }
                    }
                    memcpy(dest,g_master_backbuffer,bar1::console);
                    memcpy(last,dest,bar1::console);
                    memcpy(snapshot,dest,bar1::console);
                    bar1::shadow=reinterpret_cast<uint32_t*>(dest);
                    bar1::previous=reinterpret_cast<uint32_t*>(last);
                    damage::snapshot=reinterpret_cast<uint32_t*>(snapshot);
                    damage::under.pixels=reinterpret_cast<uint32_t*>(backdrop);
                    damage::under.frozen=reinterpret_cast<uint32_t*>(snapshot+host_bytes);
                    damage::layers.enabled=trace.vram.scan_pair && live.flips.active;
                    underlay.pa=0;
                    damage::collected.full();
                    live.copies.readback.enabled=live.flips.active;
                    damage::events.enabled=live.flips.active;
                    damage::events.hardware=cursor.active;
                    if (cursor.active) {
                        TtyIrqGuard irq;
                        g_hw_cursor_update=[](const OverlayCursor& p) {
                            damage::events.latest={p.x,p.y,p.edges,p.buttons};
                            return true;
                        };
                        wm_update_hardware_cursor();
                    }
                    damage::active=true;
                    front.pa=back.pa=mailbox.pa=0;
                    bar1::replacement=*fb;
                    bar1::replacement.address=dest;
                    fb=&bar1::replacement;
                    g_needs_refresh=true;
                    started=true;
                    __atomic_store_n(&disp::persistent,true,__ATOMIC_RELEASE);
                    bool ok=true;
                    auto loop=[&] {
                        const bool dedicated=cpu_local().index && cpu_local().index==dispatch::processor &&
                            g_smp_compositor_cpu && cpu_local().index!=g_smp_compositor_cpu && g_compositor_fine_wait;
                        const auto hz=gr::desktop_hz(period_us,gr::full_requested,dedicated);
                        const auto interval=gr::desktop_period(period_us,gr::full_requested,dedicated);
                        live.lock.full=gr::full_requested && dedicated;
                        live.lock.native=live.flips.active;
                        live.pace.period_us=interval;
                        live.flip_timing.target_us=interval;
                        if (gr::full_requested && !live.lock.full)
                            io.checkpoint("15A conservative cadence, dedicated timed presenter unavailable");
                        __atomic_store_n(&disp::timed_period_us,interval,__ATOMIC_RELEASE);
                        __atomic_store_n(&disp::timed_hz,hz,__ATOMIC_RELEASE);
                        io.progress("14B compositor period us:",interval);
                        io.progress("10B desktop target Hz:",hz);
                        uint64_t last_begin=0;
                        io.progress("10A compositor CPU:",g_smp_compositor_cpu);
                        io.progress("10A presenter CPU:",cpu_local().index);
                        io.progress("16A display hold ms:",g_tick_count-held_at);
                        io.progress("17C display hold us:",(io.cycles()-held_cycles)/(io.cycles_per_ms()/1000));
                        io.progress("17C worker to live ms:",g_tick_count-disp::log.started);
                        io.checkpoint(disp::integrated ? "10A live desktop, 17C integrated driver" : "10A live desktop, F10 to stop");
                        const auto began=g_tick_count;
                        CpuInfo previous_cpu[2]{};
                        auto sample_cpu=[&](bool log) {
                            const unsigned ids[]={g_smp_compositor_cpu,cpu_local().index};
                            for (unsigned i=0;i<2;++i) {
                                if (ids[i]>=SMP_MAX_CPUS) continue;
                                auto* local=__atomic_load_n(&g_cpu_registry[ids[i]],__ATOMIC_ACQUIRE);
                                if (!local) continue;
                                const auto now=cpu_info_snapshot(*local);
                                auto& old=previous_cpu[i];
                                if (log && old.sampled_at && now.sampled_at>old.sampled_at && now.idle_cycles>=old.idle_cycles) {
                                    const auto elapsed=now.sampled_at-old.sampled_at,idle=now.idle_cycles-old.idle_cycles;
                                    io.progress(i?"15A presenter CPU busy per mille:":"15A compositor CPU busy per mille:",
                                        idle>=elapsed ? 0 : 1000-idle*1000/elapsed);
                                }
                                old=now;
                            }
                        };
                        if (tracing) sample_cpu(false);
                        // Per-operation load excludes time halted on the AP timer.
                        // Track unanimated updates separately from procedural scenes.
                        struct Work {
                            unsigned count=0;
                            uint64_t cycles=0;
                            void add(CpuInfo a,CpuInfo b) {
                                if (b.sampled_at<a.sampled_at || b.idle_cycles<a.idle_cycles) return;
                                const auto span=b.sampled_at-a.sampled_at,halt=b.idle_cycles-a.idle_cycles;
                                cycles+=span>halt ? span-halt : 0;
                                ++count;
                            }
                        } costs[5]{},wait_cost{};
                        bool quiet_wait=false;
                        USBStorageWaitProbe usb_start{};
                        if (detailed) {
                            storage_irq_guard irq;
                            usb_start=usb_storage_probe;
                            const bool observe=g_kernel_gate.enabled && !g_gate_observer &&
                                g_kernel_gate.owner==cpu_local().index+1;
                            latency::live.start(stall_clock(),io.cycles_per_ms()/1000,
                                                g_smp_compositor_cpu,cpu_local().index,observe);
                            if (observe) {
                                g_gate_slice=latency::live.origin;
                                g_gate_observer=[](bool wait,unsigned cpu,uint64_t a,uint64_t b) {
                                    auto* task=g_current_task;
                                    latency::live.observe(wait,cpu,task?unsigned(task->pid):~0u,
                                                          task?task->executable:nullptr,a,b);
                                };
                            }
                            live.pace.interval=[](unsigned frame,uint64_t a,uint64_t b,bool late) {
                                storage_irq_guard irq;
                                latency::live.interval(frame,a,b,late);
                            };
                        }
                        uint64_t last_frame=began,last_health=began,next_poll=began+250,next_log=began+5000;
                        const auto renew=[&] {
                            io.deadline=last_frame+5500;
                            __atomic_store_n(&watchdog_deadline,io.deadline+250,__ATOMIC_RELEASE);
                        };
                        renew();
                        monitor::Sampler metrics{};
                        auto sample_display=[&] {
                            metrics.update(g_tick_count,period_us,live.flips.active,
                                           live.flips.active ? live.native_frames : live.shown,
                                           live.copies.gr_us,live.copies.all_ce_us,live.clocks,live.last_sm_mhz);
                        };
                        sample_display();
                        __atomic_store_n(&disp::display,disp::live,__ATOMIC_RELEASE);
                        while (!__atomic_load_n(&disp::stop_requested,__ATOMIC_ACQUIRE)) {
                            const auto now=g_tick_count;
                            sample_display();
                            if (now-last_frame>=3000 || now+1500>=io.deadline ||
                                (!disp::integrated && __atomic_load_n(&disp::log.failed,__ATOMIC_ACQUIRE))) {
                                io.checkpoint("10A frame deadline or trace failure");
                                ok=false;
                                break;
                            }
                            if (now>=next_poll) {
                                const auto result=rm::poll(block,io,trace,true,live.flips.active);
                                if (result!=rm::State::drained) {
                                    io.checkpoint(result==rm::State::display_fault ?
                                        "16A.1 display error latched, stopping for verified software recovery" :
                                        "10A RM notification drain failed");
                                    ok=false;
                                    break;
                                }
                                next_poll=now+250;
                            }
                            if (disp::display_state()==disp::frame_ready) {
                                const auto cpu_start=detailed ? cpu_info_snapshot(cpu_local()) : CpuInfo{};
                                const auto pointer=damage::events.queued;
                                const bool quiet=damage::events.quiet,moved=damage::events.moved;
                                quiet_wait=quiet;
                                last_begin=damage::queued_begin;
                                int adjust=0;
                                if (!quiet && damage::queued_rain.valid()) {
                                    const unsigned y=gr::line(head);
                                    adjust=live.lock.correction(y,period_us,damage::queued_begin,
                                                                io.cycles(),io.cycles_per_ms(),
                                                                damage::queued_rain.stack.blurs()>=2);
                                }
                                __atomic_store_n(&damage::phase_adjust_us,adjust,__ATOMIC_RELEASE);
                                // Ownership of the shared descriptor may return to the
                                // compositor before the display notification arrives.
                                const auto scene=damage::queued_rain;
                                head.released=false;
                                if (cursor.active) {
                                    const bool shape=pointer.x>=0 && pointer.y>=0 &&
                                        (painted.edges!=pointer.edges || painted.buttons!=pointer.buttons);
                                    if ((shape && live.outstanding() && !live.finish_flip(window,io,head)) ||
                                        (shape && !paint_cursor(pointer)) || !cursor.move(io,pointer.x,pointer.y)) {
                                        if ((live.outstanding() && !live.finish_flip(window,io,head)) ||
                                            !cursor.stop(live.flips,io)) { ok=false; break; }
                                        TtyIrqGuard irq;
                                        g_hw_cursor_update=nullptr;
                                        damage::events.hardware=false;
                                        wm_dirty_add(0,fb->width-1,0,fb->height-1);
                                        g_needs_refresh=true;
                                        io.checkpoint("15B runtime software cursor fallback");
                                    }
                                }
                                // A clean sweep never claims a bank or issues GR/CE work.
                                // Retain periodic PCI, engine and head checks while idle.
                                if (quiet && (live.outstanding() ||
                                    (now-last_health>=100 && (!ready() || !live.flips.head_ok(io))))) {
                                    io.checkpoint("15C idle health check failed");
                                    ok=false;
                                    break;
                                }
                                if (!quiet || now-last_health>=100) last_health=now;
                                if (!quiet && !live.present(window,io,head,ready,trace.vram.root,damage::snapshot,
                                                  bar1::previous,damage::queued,scene)) {
                                    io.checkpoint("10B upload, timing or scanout check failed");
                                    ok=false;
                                    break;
                                }
                                __atomic_store_n(&damage::completed,live.shown,__ATOMIC_RELAXED);
                                const unsigned bucket=quiet ? (moved ? 1 : 0) :
                                    scene.valid() && !scene.stack.apps ? 4 : moved ? 2 : 3;
                                if (detailed) costs[bucket].add(cpu_start,cpu_info_snapshot(cpu_local()));
                                last_frame=g_tick_count;
                                renew();
                                if (!head.released)
                                    __atomic_store_n(&disp::display,disp::live,__ATOMIC_RELEASE);
                                if (tracing && last_frame>=next_log && next_log-began<=40000) {
                                    sample_cpu(true);
                                    live.checkpoint(io);
                                    next_log=began+2*(next_log-began);
                                }
                            }
                            if (live.outstanding()) {
                                // Only a published successor allows deferral.
                                if (disp::display_state()!=disp::frame_ready) {
                                    io.checkpoint("15A successor ownership lost");
                                    ok=false;
                                    break;
                                }
                                continue;
                            }
                            if (dedicated) {
                                const auto before=detailed ? cpu_info_snapshot(cpu_local()) : CpuInfo{};
                                if (dispatch::wait_for_frame(false,quiet_wait ? 8000 : 1000)) {
                                    if (detailed) wait_cost.add(before,cpu_info_snapshot(cpu_local()));
                                    continue;
                                }
                            }
                            if (live.lock.full) {
                                const unsigned us=gr::handoff_wait(last_begin,io.cycles(),io.cycles_per_ms(),period_us);
                                if (us && head.rest(us)) continue;
                            }
                            task_sleep_ms(1);
                        }
                        monitor::gpu.publish({});
                        if (ok && live.outstanding()) {
                            ok=live.finish_flip(window,io,head);
                            __atomic_store_n(&damage::completed,live.shown,__ATOMIC_RELAXED);
                        }
                        if (detailed) {
                            storage_irq_guard irq;
                            if (latency::live.gate) g_gate_observer=nullptr;
                            latency::live.active=false;
                            live.pace.interval=nullptr;
                            usb_start.transfers=usb_storage_probe.transfers-usb_start.transfers;
                            usb_start.poll_only=usb_storage_probe.poll_only-usb_start.poll_only;
                            usb_start.sleeps=usb_storage_probe.sleeps-usb_start.sleeps;
                        }
                        __atomic_store_n(&disp::display,disp::held,__ATOMIC_RELEASE);
                        __atomic_store_n(&disp::timed_period_us,0u,__ATOMIC_RELEASE);
                        __atomic_store_n(&disp::timed_hz,0u,__ATOMIC_RELEASE);
                        __atomic_store_n(&damage::phase_adjust_us,0,__ATOMIC_RELEASE);
                        if (detailed) {
                            io.progress("15A live writer USB transfers:",usb_start.transfers);
                            io.progress("15A live writer USB poll only:",usb_start.poll_only);
                            io.progress("15A live writer USB sleeps:",usb_start.sleeps);
                        }
                        {
                            TtyIrqGuard irq;
                            if (damage::events.hardware) g_hw_cursor_update=nullptr;
                            damage::events.hardware=damage::events.enabled=false;
                        }
                        damage::active=false;
                        io.progress("15B cursor moves:",cursor.moves);
                        io.progress("15B cursor images:",cursor.shapes);
                        io.progress("15B cursor FIFO retries:",cursor.retries);
                        io.progress("15C skipped clean snapshots:",damage::events.skips);
                        io.progress("15C heartbeat snapshots:",damage::events.beats);
                        io.progress("15C pointer only snapshots:",damage::events.only);
                        if (detailed) {
                            const char* names[]={"15D idle checks:","15D pointer only:","15D moving with damage:",
                                                 "15D desktop updates:","15D animated updates:"};
                            for(unsigned i=0;i<5;++i) {
                                io.progress(names[i],costs[i].count);
                                io.progress("15D active us:",costs[i].cycles/(io.cycles_per_ms()/1000));
                            }
                            io.progress("15D wait overhead us:",wait_cost.cycles/(io.cycles_per_ms()/1000));
                        }
                        io.progress("15D notifier reads:",live.flips.polls);
                        // Only the CPU reads these planes. Leave destruction
                        // to the compositor after its last possible capture.
                        __atomic_store_n(&damage::layers.retired,true,__ATOMIC_RELEASE);
                        // A retained tint is only valid while the shader owns scanout.
                        if (damage::rain.tint.mode || damage::rain.stack.active) {
                            wm_dirty_add(0,fb->width-1,0,fb->height-1);
                            g_needs_refresh=true;
                        }
                        if (tracing) sample_cpu(true);
                        io.progress("10A live ms:",g_tick_count-began);
                    };
                    dispatch::run(loop);
                    const auto action=__atomic_load_n(&disp::power_action,__ATOMIC_ACQUIRE);
                    if (action!=disp::manual) {
                        io.checkpoint(action==disp::restart ? "17C restart requested while accelerated" :
                                                             "17C shutdown requested while accelerated");
                    }
                    if (!cursor.stop(live.flips,io)) {
                        io.checkpoint("15B cursor restoration unconfirmed");
                        ok=false;
                    }
                    if (live.flips.active || live.flips.dirty) {
                        if (ok && live.native_frames && __atomic_load_n(&disp::stop_requested,__ATOMIC_ACQUIRE)) {
                            io.checkpoint(action==disp::manual ? "15A F10 staging final desktop at origin" :
                                                               "17C staging final desktop for power action");
                            const bool staged=live.stage_origin(window,io,head,ready,trace.vram.root);
                            io.progress(action==disp::manual ? "15A F10 desktop samples matched:" :
                                                              "17C power desktop samples matched:",staged);
                            ok=ok && staged;
                        }
                        origin_known=live.flips.restore(window,io,head);
                        if (!origin_known) io.checkpoint("12D firmware scanout restore unconfirmed");
                        ok=ok && origin_known && live.native_frames>=2 && !live.flips.failures;
                    }
                    io.progress("15A snapshot notifications:",dispatch::signals);
                    io.progress("15A snapshot timer wakes:",dispatch::timeouts);
                    io.progress("15A fixed status reads:",status.hits);
                    io.progress("15A other BAR reads:",status.other);
                    if (tracing) {
                        live.checkpoint(io,true);
                        if (detailed) latency::live.report(io);
                        live.report(io);
                    }
                    if (ok && action==disp::manual) io.checkpoint("10A F10 stop requested");
                    return ok && live.shown>=2 && (live.native_frames>=2 || live.animated>=2 || live.app_frames>=2);
                };
                return motion.start(window,io,status,safe,trace,bell,samples,call,copy_pa,
                                    reinterpret_cast<uint32_t*>(dest),reinterpret_cast<uint32_t*>(last),live_session);
            };
            session_result=gr::activate(block,io,trace,plan,window,status,safe,bootstrap,user,passed,animate);
            if (trace.display_faults) {
                passed=false;
                if (session_result!=rm::State::answered || trace.graphics.scheduled ||
                    trace.graphics.copy_scheduled || !origin_known ||
                    rm::poll(block,io,trace,true)!=rm::State::drained) {
                    session_result=rm::State::failed;
                    io.checkpoint("16A.1 display fault cleanup not verified");
                } else io.checkpoint("16A.1 original scanout and engine shutdown verified");
            }
            selector_ok=window.access.finish();
            bar1::map_window(false);
            if (!selector_ok) io.checkpoint("9A PRAMIN selector restore failed");
            return;
        }
        const unsigned grce=io.read(0x1040d8);
        auto& ch=trace.channel;
        ch.engine=channel::choose(c,grce);
        io.progress("GRCE mask:",grce);
        io.progress("Selected copy engine type:",ch.engine);
        if (!ch.engine) {
            io.checkpoint("8D SKIP: missing classes or no independent copy engine");
            return;
        }
        constexpr const char* fifo_tasks[]={"8D [22] querying CE fault buffer size",
            "8D [23] allocating A06C channel group","8D [24] allocating CA6F FIFO with group VASPACE",
            "8D [25] binding copy engine without scheduling",
            "8D [26] requesting work submit token",
            "8D [26a] querying CE runlist","8D [26b] reading FIFO device table",
            "8D [27] enabling CA6F with A06F channel schedule",
            "8D [29] disabling CA6F with A06F channel schedule"};
        static_assert(sizeof(fifo_tasks)/sizeof(*fifo_tasks)==rm::fifo_steps);
        channel::ChannelSamples samples{};
        auto sample=[&](const char* stage) { samples.read(bar,io,stage); return samples.active(); };
        for (unsigned j=0;j<rm::fifo_steps;++j) {
            io.checkpoint(fifo_tasks[j]);
            if (j==2 || j==rm::enable_step) {
                if (!iommu.reg(dma::direct.iommu+0x18,ctl) || (ctl&(1ULL|(1ULL<<40))) ||
                    io.command()!=7 || io.read(0x1040d8)!=grce) {
                    io.checkpoint("8D stopped: DMA or copy engine state changed");
                    return;
                }
                if (j==2) methods.pa=0; // pin before publishing, including uncertain submissions
            }
            session_result=channel::submit(block,io,trace,grce);
            if (session_result==rm::State::answered)
                io.progress("FIFO operation status:",ch.status);
            else if (trace.status)
                io.progress("FIFO RPC error:",trace.status);
            else io.checkpoint("FIFO stopped before a validated reply");
            if (session_result!=rm::State::answered || ch.status) return;
            if (!j) {
                io.progress("CE fault buffer bytes:",ch.method_size);
                ch.method_pa=methods.pa;
                if (!channel::method_valid(ch)) {
                    ch.method_pa=0;
                    io.checkpoint("8D stopped: unsupported CE fault buffer size");
                    return;
                }
            }
            if (j==1) io.progress("RM group handle:",rm::group_id);
            if (j==2) io.progress("RM FIFO handle:",rm::channel_id);
            if (j==4) {
                io.progress("Work submit token:",ch.token);
                if (!channel::valid_token(ch.token)) {
                    io.checkpoint("8D stopped: invalid token");
                    return;
                }
            }
            if (j==5) {
                io.progress("CE runlist ID:",ch.runlist);
                io.progress("CE runlist PRI base:",ch.pri_base);
                io.progress("GB202 doorbell word:",channel::doorbell_word(ch));
                if (!channel::doorbell_word(ch)) {
                    io.checkpoint("8D stopped: missing or inconsistent runlist");
                    return;
                }
            }
            if (j==6) {
                io.progress("CE CHRAM base:",ch.chram);
                io.progress("CE PBDMA ID:",ch.pbdma);
                io.progress("CE MMU fault ID:",ch.mmu_fault_id);
                io.progress("Channel vector:",ch.token&0xfff);
                nvidia::trace::value("USERD physical VRAM:",trace.vram.root-2*vram::span+channel::userd_offset);
                samples.offset=channel::channel_register(ch);
                if (samples.offset) io.progress("CHRAM BAR0 offset:",samples.offset);
                sample("CHRAM before scheduling:");
                if (!samples.disabled() || (samples.seen&0x1030)) {
                    io.checkpoint("8D stopped before activation: CHRAM unavailable, enabled or faulted");
                    return;
                }
            }
            if (j==rm::enable_step) {
                const bool enabled=samples.confirm(bar,io,true);
                io.progress("CA6F activation verified:",enabled);
                if (!enabled) {
                    io.checkpoint("8D marker withheld, proceeding to channel disable");
                    continue;
                }
                io.checkpoint("8D [28] marker first, copy only on verified fetch");
                if (iommu.reg(dma::direct.iommu+0x18,ctl) && !(ctl&(1ULL|(1ULL<<40))) &&
                    io.command()==7 && io.read(0x1040d8)==grce) {
                    io.progress("CE TSC cycles per ms:",io.cycles_per_ms());
                    bar1::map_window(true);
                    MemoryWindow w;
                    auto ready=[&]() {
                        return nvidia::trace::display_state()==nvidia::trace::held &&
                               !io.expired() && io.command()==7 && io.read(0x1040d8)==grce &&
                               iommu.reg(dma::direct.iommu+0x18,ctl) && !(ctl&(1ULL|(1ULL<<40)));
                    };
                    const bool match=channel::run_suite(trace,io,w,sample) &&
                        g_tick_count+2200<io.deadline && strip.run(trace,io,w,sample,ready);
                    if (match && ready() && g_tick_count+7500<io.deadline) {
                        namespace disp=nvidia::trace;
                        memcpy(dest,g_master_backbuffer,bar1::console);
                        memcpy(last,dest,bar1::console);
                        bar1::shadow=reinterpret_cast<uint32_t*>(dest);
                        bar1::previous=reinterpret_cast<uint32_t*>(last);
                        memcpy(snapshot,dest,bar1::console);
                        damage::snapshot=reinterpret_cast<uint32_t*>(snapshot);
                        damage::active=true;
                        front.pa=back.pa=mailbox.pa=0; // keep both pinned through recovery
                        bar1::replacement=*fb;
                        bar1::replacement.address=dest;
                        fb=&bar1::replacement;
                        g_needs_refresh=true;
                        started=true;
                        io.checkpoint("8D [28g] live desktop starting");
                        const uint64_t began=g_tick_count;
                        uint64_t last_frame=began,next_poll=began+250;
                        unsigned checkpoints=0;
                        bool wrapped=false;
                        __atomic_store_n(&disp::persistent,true,__ATOMIC_RELEASE);
                        bool ok=true;
                        auto set_mode=[](unsigned state) {
                            __atomic_store_n(&disp::display,state,__ATOMIC_RELEASE);
                        };
                        auto run_live=[&]() {
                            dispatch::Load load{};
                            load.sample(false);
                            io.progress("8D compositor CPU:",g_smp_compositor_cpu);
                            io.progress("8D presenter CPU:",cpu_local().index);
                            io.checkpoint("8E async snapshot, alternating VRAM uploads");
                            set_mode(disp::live);
                            auto safe=[&]() {
                                return disp::display_state()==disp::frame_ready &&
                                       g_tick_count+1000<io.deadline && io.command()==7 &&
                                       io.read(0x1040d8)==grce && iommu.reg(dma::direct.iommu+0x18,ctl) &&
                                       !(ctl&(1ULL|(1ULL<<40)));
                            };
                            // Renew the deadline only on a completed frame. F10
                            // requests an orderly stop between fenced batches.
                            while (!__atomic_load_n(&disp::stop_requested,__ATOMIC_ACQUIRE)) {
                                const auto now=g_tick_count;
                                if (now-last_frame>=3000 || now+1000>=io.deadline ||
                                    (!disp::integrated && __atomic_load_n(&disp::log.failed,__ATOMIC_ACQUIRE))) {
                                    io.checkpoint("8D frame deadline or USB logging failure");
                                    ok=false;
                                    break;
                                }
                                if (now>=next_poll) {
                                    if (rm::poll(block,io,trace,true)!=rm::State::drained) {
                                        io.checkpoint("8D RM notification drain failed");
                                        ok=false;
                                        break;
                                    }
                                    next_poll=now+250;
                                }
                                if (disp::display_state()==disp::frame_ready) {
                                    ok=desktop.present(trace,io,w,sample,safe,damage::snapshot,bar1::previous,&damage::queued);
                                    if (!ok) break;
                                    last_frame=g_tick_count;
                                    io.deadline=last_frame+5500;
                                    __atomic_store_n(&watchdog_deadline,io.deadline+250,__ATOMIC_RELEASE);
                                    set_mode(disp::live);
                                    if (!wrapped && ch.verified_entries>channel::entries) {
                                        io.checkpoint("8D first FIFO slot reused and verified");
                                        wrapped=true;
                                    }
                                    if (checkpoints<4 && last_frame-began>=(5000u<<checkpoints)) {
                                        ++checkpoints;
                                        io.progress("8D live verified entries:",ch.verified_entries);
                                        io.progress("8D live multi-copy frames:",desktop.batches);
                                        io.progress("8D live mean worker us:",desktop.total_us/desktop.frames);
                                    }
                                }
                                task_sleep_ms(1);
                            }
                            // An in-progress frame may finish in host RAM. Its CAS
                            // cannot re-arm the worker after this transition.
                            set_mode(disp::held);
                            damage::active=false;
                            load.sample(true);
                        };
                        dispatch::run(run_live);
                        io.progress("8E pipelined uploads:",desktop.overlaps);
                        io.progress("8E checked rows:",desktop.sampled_rows);
                        const auto scale=io.cycles_per_ms();
                        if (scale>=1000) {
                            io.progress("8E total upload ms:",desktop.upload_cycles/scale);
                            io.progress("8E total fence wait ms:",desktop.wait_cycles/scale);
                            io.progress("8E total verify ms:",desktop.verify_cycles/scale);
                            io.progress("8E KiB per second:",(desktop.bytes/1024)*1000/(g_tick_count-began+1));
                        }
                        passed=ok && desktop.initial==live::height && desktop.updates && wrapped;
                        if (ok) io.checkpoint("8D F10 stop requested");
                        io.progress("8D live ms:",g_tick_count-began);
                        io.progress("8D FIFO wraps:",ch.verified_entries/channel::entries);
                        io.progress("8D multi-copy frames:",desktop.batches);
                        io.progress("8D peak rectangles per frame:",desktop.peak_jobs);
                        io.progress("8D mean worker us:",desktop.frames ? desktop.total_us/desktop.frames : 0);
                        io.progress("8D peak worker us:",desktop.peak_us);
                        io.progress("8D bytes copied high:",desktop.bytes>>32);
                        io.checkpoint(ok ? "8D live loop ended" : "8D live submission or readback failed");
                        io.progress("8D frames inspected:",desktop.frames);
                        io.progress("8D initial rows:",desktop.initial);
                        io.progress("8D changed rectangles verified:",desktop.updates);
                        io.progress("8D bytes copied low:",desktop.bytes);
                    }
                    const bool restored=w.access.finish();
                    selector_ok=restored;
                    bar1::map_window(false);
                    if (!restored) io.checkpoint("FAIL CE selector restore");
                    ch.copied=match && restored;
                }
                io.progress("Verified GPFIFO entries:",ch.verified_entries);
                io.progress("Marker GPPut published:",ch.submitted);
                io.progress("Marker and guards verified:",ch.marker_seen);
                io.progress("Copy GPPut published:",ch.copy_sent);
                io.progress("CE copy and guards verified:",ch.copied);
                continue; // always attempt removal after successful scheduling
            }
            if (j==rm::disable_step) {
                const bool disabled=samples.confirm(bar,io,false);
                io.progress("CA6F disable verified:",disabled);
                if (!disabled) {
                    io.checkpoint("8D disable unconfirmed, display recovery blocked");
                    session_result=rm::State::failed;
                }
                samples.report(io);
                if (disabled && strip.dirty && nvidia::trace::display_state()==nvidia::trace::held) {
                    // Never race a pending GPU write. Repair is a recovery path only.
                    bar1::map_window(true);
                    MemoryWindow repair;
                    const bool fixed=strip.compare(repair,false,true) && strip.compare(repair,false);
                    const bool selector_ok=repair.access.finish();
                    bar1::map_window(false);
                    strip.dirty=!(fixed && selector_ok);
                    io.checkpoint(strip.dirty ? "8D CPU repair failed" : "8D CPU repair verified");
                }
                if (strip.dirty) session_result=rm::State::failed;
                io.progress("8D strip verified:",strip.drawn);
                io.progress("8D GPU restore verified:",strip.restored);
                // R570 CE method buffer is pinned and zeroed before publication.
                // Changes are diagnostic only and do not identify a fault code.
                auto* buf=reinterpret_cast<const volatile uint32_t*>(HHDM+ch.method_pa);
                unsigned changed=0;
                for (unsigned k=0;k<ch.method_size/4;++k) {
                    const unsigned word=buf[k];
                    if (!word) continue;
                    if (!changed) {
                        io.progress("CE method buffer first offset:",k*4);
                        io.progress("CE method buffer first value:",word);
                    }
                    ++changed;
                }
                io.progress("CE method buffer nonzero words:",changed);
            }
            if (j<rm::enable_step && !verify_vram(trace,false)) {
                session_result=rm::State::failed;
                return;
            }
        }
    });
    const bool parked=rm::park(trace,r.restored && session_result==rm::State::answered);
    __atomic_store_n(&watchdog_deadline,0,__ATOMIC_RELEASE);
    if (!r.submitted) block.command.header.write=0;
    s.owner=(r.submitted || (r.result!=Result::not_ready && !r.restored))
            ? fw::Ownership::quarantined : fw::Ownership::host_owned;
    bool recovered=false;
    if (!r.submitted) nvidia::trace::release_display();
    else {
        if (!r.restored) nvidia::trace::note("8D recovery blocked by PCI restore failure");
        else if (!origin_known)
            nvidia::trace::note("12D recovery withheld: original scanout not confirmed");
        else if (!parked)
            nvidia::trace::note("8D recovery blocked by incomplete RM session");
        else {
            nvidia::trace::note("8D [30] hierarchy parked and PCI restored, checking display");
            if (!selector_ok) nvidia::trace::note("8D selector restore failed");
            else if (nvidia::trace::synced() || motion.dirty) {
                if (started) {
                    // Scanout no longer matches the pre-launch strip snapshot.
                    // Repaint every block after a partial or uncertain transfer.
                    // Verify one fallback write batch even on an idle desktop.
                    bar1::force_blocks=passed && !gr::selected ? 1 : bar1::blocks;
                    bar1::map_window(true);
                    if (trace.display_faults)
                        io.checkpoint("16A.1 display fault, returning to software presentation");
                    nvidia::trace::publish_recovery(nvidia::trace::windowed);
                    recovered=true;
                } else {
                    if (gr::selected && motion.dirty) {
                        bar1::map_window(true);
                        MemoryWindow window;
                        const bool restored=gr::paint(window,io,reinterpret_cast<uint32_t*>(last),true);
                        io.progress("9D restored desktop row samples OK:",restored);
                        io.deadline=g_tick_count+12000;
                        passed=passed && restored && gr::read_frame(window,io,trace.vram.root,
                                                                    reinterpret_cast<uint32_t*>(dest));
                        selector_ok=window.access.finish();
                        bar1::map_window(false);
                    }
                    if (selector_ok) recovered=bar1::restore(trace.info);
                }
            }
            else nvidia::trace::note("8D recovery blocked by USB trace sync failure");
        }
        if (!recovered) {
            nvidia::trace::note("8D no verified display path, compositor remains paused");
            __atomic_store_n(&nvidia::trace::display,nvidia::trace::changed,__ATOMIC_RELEASE);
        }
    }
    report_text("NVIDIA Phase 17C result");
    report_text(outcome(r.result));
    if (r.result==Result::not_ready) return;
    report_value("NVIDIA FSP request submitted:",r.submitted);
    report_value("NVIDIA FSP response type:",r.reply[1]);
    report_value("NVIDIA FSP response error:",r.reply[4]);
    report_value("NVIDIA GSP mailbox 0:",r.mb0);
    report_value("NVIDIA GSP mailbox 1:",r.mb1);
    report_value("NVIDIA GSP final HWCFG2:",r.hw);
    report_value("NVIDIA GSP final CPUCTL:",r.control);
    if (trace.state!=rm::State::idle) {
        report_value("NVIDIA RM WPR verified field:",trace.verified);
        report_value("NVIDIA RM commands consumed:",trace.consumed);
        report_value("NVIDIA RM reply producer:",trace.posted);
        report_value("NVIDIA RM reply consumer:",trace.read);
        for (unsigned i=0;i<trace.events && i<6;++i)
            report_value("NVIDIA RM event:",trace.first[i]);
        report_value("NVIDIA RM final function:",trace.fn);
        report_value("NVIDIA RM RPC length:",trace.length);
        report_value("NVIDIA RM result:",trace.status);
        report_value("NVIDIA RM private result or exception:",trace.detail);
        switch (trace.state) {
        case rm::State::ready:
            report_value("NVIDIA RM replies including allocation:",trace.replies);
            report_value("NVIDIA capability success mask:",trace.caps.valid);
            report_value("NVIDIA VASPACE steps completed:",trace.vram.completed);
            report_value("NVIDIA FIFO steps completed:",trace.channel.completed);
            if (gr::selected) {
                report_value("NVIDIA 15A GR replies:",trace.graphics.replies);
                report_text(parked && selector_ok && passed && recovered && started ?
                            "NVIDIA 17C PASS: compositor samples verified, GR and CE disabled and PCI restored" :
                            "NVIDIA 17C incomplete: check compositor samples, GR, CE and recovery");
            } else if (parked)
                report_text(trace.channel.completed==rm::fifo_steps && trace.channel.copied && trace.vram.verified && strip.restored && passed && nvidia::trace::display_state()==nvidia::trace::windowed ?
                    "NVIDIA 8D PASS: live desktop verified, channel disabled" :
                    "NVIDIA 8D incomplete: check queue, live updates and recovery");
            else {
                report_text("NVIDIA 8D RM session incomplete after GSP_INIT_DONE");
                report_value("NVIDIA RM stop code:",static_cast<unsigned>(session_result));
            }
            break;
        case rm::State::timeout: report_text("NVIDIA RM initialization timed out"); break;
        case rm::State::invalid_queue: report_text("NVIDIA RM queue invalid"); break;
        case rm::State::invalid_message: report_text("NVIDIA RM message invalid"); break;
        case rm::State::failed: report_text("NVIDIA RM firmware reported error"); break;
        default: report_text("NVIDIA RM unsupported request or event limit"); break;
        }
    }
    report_text((r.restored ? "NVIDIA PCI command restored" :
                              "NVIDIA WARNING: PCI restore unconfirmed; power off"));
    if (s.owner==fw::Ownership::quarantined)
        report_text("NVIDIA firmware memory quarantined until power off; no retry");
}

static volatile MCFGHeader* worker_mcfg;
static unsigned worker_entries;
static bool worker_launch;
static block_device* worker_disk;
static bool running;
static void worker() {
    __asm__ volatile("sti" ::: "memory");
    const bool recording=worker_disk && trace::begin(worker_disk,worker_launch);
    if (trace::integrated || recording) {
        if (!recording) trace::log.started=g_tick_count;
        if (trace::integrated) trace::note("17C automatic boot, audio enabled, before desktop");
        if (gr::full_requested) trace::note("15A full refresh requested, layered compositor");
        if (gr::full_requested) trace::note("15A app backdrop cache disabled");
        if (worker_launch) trace::note(gr::selected ? "15A desktop compositor selected" :
                                                     "8D+8E desktop comparison selected");
        if (recording) report_text("NVIDIA RTX5080.TXT verified on boot USB");
        if (g_tick_count<__atomic_load_n(&watchdog_deadline,__ATOMIC_ACQUIRE))
            launch(worker_mcfg,worker_entries,worker_launch);
        else report_text("NVIDIA USB initialization exceeded watchdog deadline");
        // On a machine without the adapter the launch option can still
        // exercise the dedicated CPU handoff, with no GPU accesses.
        if (worker_launch && !gb203_count) {
            auto probe=[] {
                trace::value("8D placement probe compositor CPU:",g_smp_compositor_cpu);
                trace::value("8D placement probe presenter CPU:",cpu_local().index);
                { dispatch::UploadScope scope; __asm__ volatile("pause"); }
                if (gr::selected && dispatch::processor && cpu_local().index==dispatch::processor) {
                    for (unsigned i=0;i<100 && !dispatch::signals;++i)
                        if (!dispatch::wait_for_frame(true)) break;
                    trace::value("15A handoff probe notifications:",dispatch::signals);
                    trace::value("15A handoff probe timer wakes:",dispatch::timeouts);
                }
                task_sleep_ms(2);
                trace::note("8D CPU placement probe returned");
            };
            dispatch::run(probe);
        }
        trace::note("Driver worker finished");
        __atomic_store_n(&trace::log.finished,true,__ATOMIC_RELEASE);
        if (recording && trace::deferred) {
            const bool saved=trace::finish_deferred();
            print((char*)(saved ? "NVIDIA RTX5080.TXT saved and verified" :
                                  "NVIDIA shutdown trace unavailable"));
        }
    } else print((char*)"NVIDIA trace initialization failed, no GPU launch");
    if (trace::integrated) {
        fw::session.discard(); // only when ownership never passed to hardware
        print((char*)"NVIDIA 17C integrated worker stopped");
    }
    dispatch::cancel_unused();
    __atomic_store_n(&watchdog_deadline,0,__ATOMIC_RELEASE);
    __atomic_store_n(&running,false,__ATOMIC_RELEASE);
    task_exit();
}
static void start(volatile MCFGHeader* mcfg,unsigned entries,bool allow_launch,block_device* disk) {
    worker_mcfg=mcfg;
    worker_entries=entries;
    worker_launch=allow_launch;
    worker_disk=disk;
    if (allow_launch) dispatch::prepare();
    __atomic_store_n(&watchdog_deadline,g_tick_count+10000,__ATOMIC_RELEASE);
    report_text("NVIDIA 8D preparation watchdog armed");
    __atomic_store_n(&running,true,__ATOMIC_RELEASE);
    scheduler_add_task(task_create(worker,32,trace::integrated ? "RTX 5080 driver" : "RTX 5080 diagnostic"));
}
}
