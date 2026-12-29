#pragma once
#include "gb203_bar1.h"
#include "gb203_damage.h"
#include "gb203_rm.h"
#include "gb203_trace.h"
#include "display_pacing.h"

namespace nvidia::bar1 {
// The selector is global to the GPU. Only the diagnostic task uses it until
// ownership passes to the compositor, after PCI command restoration.
constexpr uint64_t control=PCI_MMIO_VA_BASE+0x20000, window=control+0x10000;
constexpr uint64_t alias_va=PCI_MMIO_VA_BASE+0x400000000ULL;
static Baseline baseline{};
static uint32_t* shadow;
static uint32_t* previous;
static limine_framebuffer replacement{};
static volatile uint32_t& selector() {
    return *reinterpret_cast<volatile uint32_t*>(control+0xd40);
}
static void map_window(bool writable) {
    for (unsigned i=0;i<chunk;i+=4096)
        map_page(window+i,gb203_bar0+0x700000+i,NX|CACHE_DISABLE|WRITE_THROUGH|(writable?WRITABLE:0));
}
struct Access {
    uint32_t old=selector(),current=old;
    bool good=old<(1u<<22);
    bool select(uint32_t n) {
        if (!good || n>=aperture/chunk || selector()!=current) return good=false;
        if (n!=current) {
            selector()=n;
            current=n;
            if (selector()!=current) return good=false;
        }
        return true;
    }
    bool read(uint64_t addr,uint32_t& out) {
        if ((addr&3) || addr>=aperture || !select(addr>>16)) return false;
        out=*reinterpret_cast<const volatile uint32_t*>(window+(addr&65535));
        return true;
    }
    bool finish() {
        if (old>=(1u<<22)) return false;
        if (current!=old) selector()=old;
        return selector()==old && good;
    }
};
static unsigned physical_matches(Access& access) {
    auto read=[&](uint64_t a,uint32_t& v){return access.read(a,v);};
    return baseline.count(read);
}
// Report every independent predicate, even if another check already failed.
// Do not dereference a candidate aperture until the full layout is validated.
static bool layout() {
    trace::value("Boot framebuffer physical:",gb203_surface.physical);
    trace::value("Boot framebuffer bytes:",gb203_surface.bytes);
    trace::value("Expected console bytes:",console);
    trace::value("BAR1 base:",gb203_bar1);
    trace::value("Aligned master backbuffer capacity:",g_master_buffer_capacity);
    if (!fb) { trace::note("FAIL framebuffer descriptor absent"); return false; }
    trace::note("PASS framebuffer descriptor present");
    const uint64_t w=fb->width,h=fb->height,pitch=fb->pitch;
    const bool size_ok=pitch && h && h<=UINT64_MAX/pitch;
    const bool row_ok=w && w<=UINT64_MAX/4;
    trace::value("Width pixels:",w);
    trace::value("Height pixels:",h);
    trace::value("Bits per pixel:",fb->bpp);
    trace::value("Pitch bytes:",pitch);
    if (row_ok) trace::value("Expected tight pitch bytes:",w*4);
    if (size_ok) trace::value("Live pitch times height bytes:",pitch*h);
    const uint64_t addr=uint64_t(fb->address);
    const bool direct=addr && addr>=HHDM;
    if (direct) trace::value("Live framebuffer physical (HHDM):",addr-HHDM);
    bool valid=true;
    auto check=[&](bool pass,const char* yes,const char* no) {
        trace::note(pass ? yes : no);
        valid=valid && pass;
    };
    check(fb->bpp==32,"PASS 32 bpp","FAIL expected 32 bpp");
    const bool padded=w==visible_width && h==visible_height && pitch==padded_pitch;
    check(padded || (row_ok && pitch==w*4),padded ? "PASS padded pitch" : "PASS tight pitch",
          "FAIL pitch or unsupported padded layout");
    if (padded) trace::value("Skipped padding bytes per row:",pitch-w*4);
    check(size_ok && pitch*h==console,"PASS live size","FAIL live surface size or overflow");
    check(gb203_surface.bytes==console,"PASS boot size","FAIL boot surface size");
    check(gb203_bar1==0xf800000000ULL,"PASS desktop BAR1","FAIL desktop BAR1 address");
    check(gb203_surface.physical==gb203_bar1,"PASS boot offset zero","FAIL boot base differs from BAR1");
    check(direct && addr-HHDM==gb203_bar1,"PASS live address","FAIL live framebuffer outside BAR1 base");
    check(g_master_backbuffer!=nullptr,"PASS master buffer present","FAIL master buffer missing");
    check(g_master_buffer_capacity>=console,"PASS master capacity","FAIL master capacity too small");
    return valid;
}
static bool before() {
    if (!layout()) {
        trace::note("SKIP pixel sampling because framebuffer layout failed");
        return false;
    }
    trace::note("Sampling 1440 BAR1 pixels while compositor is held");
    if (!baseline.capture(static_cast<const volatile uint8_t*>(fb->address),fb->pitch!=fb->width*4)) {
        trace::note("FAIL all 1440 BAR1 samples identical");
        return false;
    }
    trace::note("PASS varied BAR1 samples");
    trace::note("Mapping PRAMIN for physical comparison");
    map_page(control,gb203_bar0+0x10f000,NX|CACHE_DISABLE|WRITE_THROUGH|WRITABLE);
    map_window(false);
    Access a;
    trace::value("PRAMIN selector before launch:",a.old);
    unsigned completed=0;
    auto read=[&](uint64_t addr,uint32_t& out) {
        if (!a.read(addr,out)) {
            trace::value("FAIL PRAMIN read at byte offset:",addr);
            return false;
        }
        ++completed;
        return true;
    };
    const auto hits=baseline.count(read);
    const bool ok=a.finish();
    trace::value("PRAMIN reads completed:",completed);
    trace::note(ok ? "PASS PRAMIN access and selector restore" : "FAIL PRAMIN access or selector restore");
    trace::value("Physical zero matches before launch out of 1440:",hits);
    if (completed==blocks*4 && hits!=completed) trace::note("FAIL physical console pixels differ from BAR1");
    return ok && completed==blocks*4 && hits==completed;
}
static bool compatible(const rm::StaticInfo& info) {
    if (!info.uefi || !info.regions || info.regions>16 || info.bytes!=0x3faf00000ULL ||
        info.bar1<console || info.bar1>=info.bytes || info.bar2<console || info.bar2>=info.bytes ||
        (info.bar1&4095) || (info.bar2&4095) || info.non_wpr<console || info.frts<console)
        return false;
    for (unsigned j=0;j<info.regions;++j) {
        auto& r=info.region[j];
        if (r.limit<r.base || r.limit>=aperture || r.protected_memory>1) return false;
        if (r.base<console && (r.protected_memory || r.reserved<console-r.base)) return false;
    }
    return true;
}
static void resume(void* address,unsigned mode) {
    replacement=*fb;
    replacement.address=address;
    fb=&replacement;
    g_needs_refresh=true;
    trace::publish_recovery(mode);
}
static bool restore(const rm::StaticInfo& info) {
    if (!info.uefi || !info.regions || info.regions>16 || info.bytes!=0x3faf00000ULL) {
        trace::note("8D unexpected RM framebuffer description");
        return false;
    }
    for (unsigned j=0;j<info.regions;++j) {
        auto& r=info.region[j];
        trace::value("Region base:",r.base);
        trace::value("Region inclusive end:",r.limit);
        trace::value("Region reserved:",r.reserved);
        trace::value("Region protected:",r.protected_memory);
    }
    Access a;
    auto read=[&](uint64_t addr,uint64_t& v) {
        uint32_t lo,hi;
        if (!a.read(addr,lo) || !a.read(addr+4,hi)) return false;
        v=lo|(uint64_t(hi)<<32);
        return true;
    };
    Probe probe{};
    const bool found=walk(read,info.bar1,info.bytes,probe);
    trace::note(found ? "8D linear BAR1 candidate found" : "8D no verified linear BAR1 candidate");
    const auto hits=physical_matches(a);
    const bool ok=a.finish();
    trace::value("BAR1 directory reads:",probe.reads);
    for (unsigned j=0;j<probe.levels;++j) trace::value("BAR1 VA zero path:",probe.path[j]);
    trace::value("Physical zero matches after RM out of 1440:",hits);
    trace::value("PRAMIN selector restored:",ok);
    if (!ok || hits!=blocks*4) return false;
    if (!compatible(info)) {
        trace::note("Console range not confirmed by RM, no remapping");
        return false;
    }
    if (found) {
        trace::value("Verified linear BAR1 offset:",probe.alias);
        if (probe.alias)
            for (uint64_t pos=0;pos<console;pos+=4096)
                map_page(alias_va+pos,gb203_bar1+probe.alias+pos,NX|WRITABLE|CACHE_DISABLE);
        auto* mapped=probe.alias ? reinterpret_cast<void*>(alias_va) : fb->address;
        auto sample=[&](uint64_t p,uint32_t& v) {
            v=*reinterpret_cast<const volatile uint32_t*>(uint64_t(mapped)+p);
            return true;
        };
        const unsigned count=baseline.count(sample);
        trace::value("BAR1 alias samples matching:",count);
        if (count==blocks*4) {
            trace::note("8D BAR1 linear mapping verified, resuming compositor");
            resume(mapped,trace::matched);
            return true;
        }
        if (probe.alias) for (uint64_t pos=0;pos<console;pos+=4096) unmap_page(alias_va+pos);
    }
    // RM may leave the console unmapped. Use host shadows and copy only
    // changed pixels, never write page tables or use an unverified BAR1 VA.
    fw::Storage front,back;
    auto* dest=front.allocate(console);
    auto* last=back.allocate(console);
    if (!dest || !last) { trace::note("Console shadow allocation failed"); return false; }
    memcpy(dest,g_master_backbuffer,console);
    memcpy(last,dest,console);
    shadow=reinterpret_cast<uint32_t*>(dest);
    previous=reinterpret_cast<uint32_t*>(last);
    front.pa=back.pa=0; // pinned for desktop lifetime
    map_window(true);
    trace::note("8D verified physical console, switching to PRAMIN shadow");
    resume(dest,trace::windowed);
    return true;
}

// Cooperatively yield at block boundaries. A dense pass grows only when
// there is headroom, and the next pass starts at the first unvisited block.
struct Budget {
    unsigned words=65536;
    void adjust(unsigned written,uint64_t us) {
        if (us>=5000 && words>16384) words/=2;
        else if (us<3500 && written>=words && words<262144) words*=2;
    }
};
static inline bool same_run(const uint32_t* a,const uint32_t* b) {
    uint64_t diff=0;
    for (unsigned j=0;j<8;j+=2) {
        uint64_t x,y;
        __builtin_memcpy(&x,a+j,8);
        __builtin_memcpy(&y,b+j,8);
        diff|=x^y;
    }
    return !diff;
}
static unsigned force_blocks;
static unsigned cadence() {
    const unsigned state=trace::display_state();
    if (state!=trace::live && state!=trace::frame_ready) return 60;
    const auto hz=__atomic_load_n(&trace::timed_hz,__ATOMIC_ACQUIRE);
    return hz ? hz : 60;
}
static uint64_t frame_ticks(uint64_t tsc,bool intel,unsigned intel_us) {
    const auto state=trace::display_state();
    return display_pacing::interval(tsc,intel,intel_us,state==trace::live || state==trace::frame_ready,
        __atomic_load_n(&trace::timed_period_us,__ATOMIC_ACQUIRE));
}
static void present() {
    // The worker owns the immutable snapshot until it publishes live.
    // The compositor keeps drawing into shadow and coalescing damage.
    if (trace::display_state()==trace::live) {
        __asm__ volatile("mfence" ::: "memory");
        if (damage::active) {
            static uint64_t next;
            static unsigned count;
            // The 15A compositor already waits to a TSC deadline. A second
            // limiter here could discard a frame after a slightly late wake.
            if (!__atomic_load_n(&trace::timed_hz,__ATOMIC_ACQUIRE)) {
                const uint64_t now=rdtsc(),interval=tsc_hz/cadence();
                if (now+interval/16<next) return;
                next=(!next || now>next+interval) ? now+interval : next+interval;
            }
            if (damage::events.skip(shadow)) return;
            if (!damage::events.quiet) {
                if (__atomic_load_n(&trace::timed_hz,__ATOMIC_ACQUIRE))
                    damage::sweep.add(damage::collected);
                else if (count++%120==0) damage::collected.full();
                damage::work.copy_start=rdtsc();
                damage::collected.publish(damage::queued,damage::snapshot,shadow);
                damage::under.publish(damage::rain,damage::queued_rain);
                if (damage::layers.enabled)
                    damage::layers.publish(damage::rain.stack,damage::queued_rain.stack);
                damage::queued_rain=damage::rain;
                damage::queued_begin=damage::frame_begin;
                damage::work.published=rdtsc();
                damage::queued_work=damage::work;
            }
        }
        unsigned expected=trace::live;
        __atomic_compare_exchange_n(&trace::display,&expected,trace::frame_ready,false,
                                    __ATOMIC_RELEASE,__ATOMIC_RELAXED);
        return;
    }
    if (trace::display_state()==trace::frame_ready && damage::active)
        __atomic_fetch_add(&damage::coalesced,1u,__ATOMIC_RELAXED);
    if (trace::display_state()!=trace::windowed) return;
    static unsigned cursor;
    static Budget budget;
    const auto start_tsc=rdtsc();
    const uint64_t ticks_per_us=tsc_hz/1000000;
    const unsigned rows=baseline.padded ? 4 : 1;
    const unsigned stride=chunk/4/rows;
    const unsigned width=baseline.padded ? visible_width : stride;
    __asm__ volatile("mfence" ::: "memory");
    Access a;
    unsigned written=0;
    bool ok=true;
    unsigned n=0;
    for (;n<blocks && written<budget.words;++n) {
        if (n && ticks_per_us && rdtsc()-start_tsc>=5000*ticks_per_us) break;
        const unsigned block=cursor;
        cursor=(cursor+1)%blocks;
        const unsigned start=block*(chunk/4);
        const bool force=force_blocks!=0;
        if (force) --force_blocks;
        bool selected=false;
        auto* target=reinterpret_cast<volatile uint32_t*>(window);
        unsigned last=0;
        for (unsigned row=0;row<rows && ok;++row)
        for (unsigned i=row*stride,end=i+width;i<end;++i) {
            // Skip equal 32-byte runs in ordinary RAM. Keep MMIO writes
            // aligned, 32 bits wide and restricted to changed pixels.
            if (!force && !(i&7) && same_run(shadow+start+i,previous+start+i)) {
                i+=7;
                continue;
            }
            const uint32_t pixel=shadow[start+i];
            if (!force && previous[start+i]==pixel) continue;
            if (!selected) {
                if (!a.select(block)) { ok=false; break; }
                selected=true;
            }
            target[i]=pixel;
            last=i;
            previous[start+i]=pixel;
            ++written;
        }
        if (!ok || (selected && target[last]!=previous[start+last])) { ok=false; break; }
    }
    if (!a.finish() || !ok) {
        __atomic_store_n(&trace::display,trace::window_error,__ATOMIC_RELEASE);
        return;
    }
    if (ticks_per_us) {
        const auto us=(rdtsc()-start_tsc)/ticks_per_us;
        budget.adjust(written,us);
        if (us>__atomic_load_n(&trace::peak_us,__ATOMIC_RELAXED))
            __atomic_store_n(&trace::peak_us,unsigned(us),__ATOMIC_RELAXED);
    }
    if (n<blocks) __atomic_add_fetch(&trace::partial,1u,__ATOMIC_RELAXED);
    if (written) __atomic_add_fetch(&trace::batches,1u,__ATOMIC_RELAXED);
    __atomic_add_fetch(&trace::copied,written,__ATOMIC_RELAXED);
}
}
