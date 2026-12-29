#pragma once

// WyzarOS RTX 5080 compositor
// Property of THE SilentScream999
// A nod to Gaben (Gabe Newell). The third scanout buffer is on Valve time.

#include "gb203_flip.h"
#include "gb203_damage.h"
#include "gb203_layers.h"
#include "gb203_upload.h"
#include "gb203_latency.h"
#include "../gui/window_alpha.h"
#include "../gui/visibility.h"

namespace nvidia::gr {
// Durations start at GPPut and end at the first observed fence. Poll
// time is a subset of that duration, including completion-page selection.
enum Stage : unsigned { HostUpload, Shader, Screen, Stages };
struct StageTime {
    unsigned elapsed=0,poll=0;
    void add(const Motion& work) {
        elapsed+=work.last_us;
        poll+=work.last_poll;
    }
};
// Peak lateness during a presentation. Keep timer expiry, reacquiring
// kernel ownership, and actively checking fences separate.
struct Delays {
    unsigned timer=0,gate=0,tick=0,poll=0,mhz=0;
    StageTime stage[Stages]{};
    unsigned upload_pixels=0,upload_count=0;
    unsigned compose_us=0,retry_us=0,snapshot_us=0,handoff_us=0,menu=0;
    bool panel=false;
    void producer(const damage::FrameWork& w,uint64_t start,uint64_t begin,uint64_t per_us) {
        if(!per_us || !start || start>w.painted || w.painted>w.copy_start ||
           w.copy_start>w.published || w.published>begin)return;
        compose_us=(w.painted-start)/per_us;
        retry_us=(w.copy_start-w.painted)/per_us;
        snapshot_us=(w.published-w.copy_start)/per_us;
        handoff_us=(begin-w.published)/per_us;
        menu=w.menu;panel=w.panel;
    }
    static void peak(unsigned& value,uint64_t us) {
        if (us>value) value=us>UINT32_MAX?UINT32_MAX:unsigned(us);
    }
    void fine(uint64_t deadline,uint64_t ready,uint64_t resumed,uint64_t per_us) {
        if (!per_us || !deadline || resumed<ready) return;
        if (ready>deadline) peak(timer,(ready-deadline)/per_us);
        peak(gate,(resumed-ready)/per_us);
    }
    void coarse(uint64_t elapsed_us,unsigned requested_us) {
        if (elapsed_us>requested_us) peak(tick,elapsed_us-requested_us);
    }
};
// The presenter records fixed-size rows in RAM. Only format them after
// presentation stops. Reserve space for a matching Lock row per gap,
// USB batches and recovery in the fixed 64 KiB file.
struct GapLog {
    static constexpr unsigned capacity=latency::detail_limit;
    struct Row {
        unsigned frame;
        uint16_t fields[19];
    };
    Row rows[capacity]{};
    unsigned used=0;
    static uint16_t clip(uint64_t x) { return x>65535 ? 65535 : uint16_t(x); }
    void append(unsigned index,unsigned kind,uint64_t gap,uint64_t input,uint64_t prep,uint64_t scan,
                const Delays& d,unsigned previous_mhz) {
        if (used==capacity) return;
        const auto& u=d.stage[HostUpload];
        const auto& g=d.stage[Shader];
        const auto& c=d.stage[Screen];
        rows[used++]={index,{clip(kind<=4?kind:0),clip(gap),clip(input),clip(prep),clip(scan),
            clip(u.elapsed),clip(g.elapsed),clip(c.elapsed),clip(u.poll),clip(g.poll),clip(c.poll),
            clip(previous_mhz),clip(d.mhz),clip(d.timer),clip(d.gate),clip(d.tick),clip(d.poll),
            clip((uint64_t(d.upload_pixels)+255)/256),clip(d.upload_count<9?d.upload_count:9)}};
    }
    template<class IO> void report(IO& io) const {
        io.progress("15A detail rows:",used);
        if (!used) return;
        io.checkpoint("Gap frame kind gap input prep scan upload shader copy upPoll grPoll cePoll prevMHz MHz timer gate tick poll upKiB cmds");
        for (unsigned i=0;i<used;++i) {
            // 4 prefix + 10 index + two 1-digit fields + 17 5-digit
            // fields and their separators fit the 120-byte trace payload.
            char line[121]="Gap ";
            unsigned pos=4;
            auto number=[&](unsigned value) {
                const unsigned first=pos;
                do { line[pos++]=char('0'+value%10); value/=10; } while (value);
                for (unsigned a=first,b=pos-1;a<b;++a,--b) {
                    char tmp=line[a]; line[a]=line[b]; line[b]=tmp;
                }
            };
            number(rows[i].frame);
            for (auto field:rows[i].fields) { line[pos++]=' '; number(field); }
            io.checkpoint(line);
        }
    }
};
// Compare the same metrics on ordinary and long intervals. A clock change
// needs a valid probe from both frames of the same animation series.
struct IntervalStats {
    uint64_t elapsed[Stages]{},poll[Stages]{};
    unsigned count=0,paired=0,drops=0,partial=0,rebuilt=0,panels=0;
    uint64_t compose=0,retry=0,snapshot=0,handoff=0;
    unsigned peak_compose=0,peak_snapshot=0;
    void add(const Delays& frame,unsigned previous_mhz) {
        ++count;
        partial+=frame.menu==1;rebuilt+=frame.menu==2;panels+=frame.panel;
        compose+=frame.compose_us;retry+=frame.retry_us;
        snapshot+=frame.snapshot_us;handoff+=frame.handoff_us;
        Delays::peak(peak_compose,frame.compose_us);
        Delays::peak(peak_snapshot,frame.snapshot_us);
        if (previous_mhz && frame.mhz) {
            ++paired;
            if (4*frame.mhz<=3*previous_mhz) ++drops;
        }
        for (unsigned i=0;i<Stages;++i) {
            elapsed[i]+=frame.stage[i].elapsed;
            poll[i]+=frame.stage[i].poll;
        }
    }
    template<class IO> void report(IO& io,bool late) const {
        io.checkpoint(late ? "15A long intervals" : "15A ordinary intervals");
        io.progress("Intervals:",count);
        if (!count) return;
        io.progress("15A mean compositor us:",compose/count);
        io.progress("15A peak compositor us:",peak_compose);
        io.progress("15A mean retry us:",retry/count);
        io.progress("15A mean snapshot us:",snapshot/count);
        io.progress("15A peak snapshot us:",peak_snapshot);
        io.progress("15A mean handoff us:",handoff/count);
        io.progress("15A Start partial repaints:",partial);
        io.progress("15A Start full repaints:",rebuilt);
        io.progress("15A panel-only repairs:",panels);
        io.progress("Valid adjacent clocks:",paired);
        io.progress("Clock decreases >=25%:",drops);
        const char* times[]={"Mean upload us:","Mean shader us:","Mean copy us:"};
        const char* waits[]={"Mean upload poll us:","Mean shader poll us:","Mean copy poll us:"};
        for (unsigned i=0;i<Stages;++i) {
            io.progress(times[i],elapsed[i]/count);
            io.progress(waits[i],poll[i]/count);
        }
    }
};
// The 12E.1 head produced increments of 5,000,000 per measured 5 ms
// refresh. Timing a deferred read on the CPU can include the next shader.
// Use only validated device deltas to choose the live minimum interval.
struct FlipTiming {
    unsigned target_us=5000;
    enum Mode : unsigned { baseline, trial, keep_one, keep_zero } mode=baseline;
    // 12E.1 first slowed at frame 394. Avoid scoring the startup burst.
    static constexpr unsigned warmup=480,window=160;
    unsigned samples=0,misses=0,reference=0,alternative=0;
    unsigned previous_area=0,valid_gaps=0,invalid_gaps=0;
    unsigned gap_us=0,periodic=0,short_spacing=0,long_spacing=0;
    uint64_t recent[3]{};
    unsigned streak=0;
    unsigned previous_kind=0;
    uint64_t last_done=0,last_put=0,last_stamp=0;
    uint64_t total_wait=0,total_copy=0;
    unsigned frames=0,peak_wait=0,late=0,late_ready=0,finished=0;
    struct Sample {
        unsigned frame,mpi,put_line,done_line,put_gap,done_gap,copy,wait,status;
        uint64_t stamp_delta;
    };
    // Short consecutive sequences expose e.g. alternating 5/10 ms gaps.
    Sample rows[18]{};
    unsigned used=0,normal_rows=0,trial_rows=0,slow_rows=0;
    bool use_zero() const { return mode==trial || mode==keep_zero; }
    static unsigned device_gap(uint64_t delta,unsigned period=5000) {
        if (!display_pacing::supported(period)) return 0;
        const unsigned ns=period*1000;
        if (delta<ns-250000 || delta>uint64_t(ns)*10) return 0;
        const unsigned remainder=delta%ns;
        return remainder<=250000 || remainder>=ns-250000 ? (delta+500)/1000 : 0;
    }
    void compare(unsigned gap,bool continuous) {
        if (mode==keep_one) return;
        if (use_zero() && !gap) { mode=keep_one; return; }
        if (mode==keep_zero) return;
        if (!continuous || !gap || gap>11500) {
            if (mode==trial) mode=keep_one;
            samples=misses=0;
            return;
        }
        if (frames<=warmup) return;
        misses+=gap>=7500;
        ++samples;
        if (mode==trial) {
            alternative=misses;
            if (samples>=16 && misses>reference+8) { mode=keep_one; return; }
        }
        if (samples<window) return;
        if (mode==baseline) {
            reference=misses;
            mode=trial;
            samples=misses=0;
        } else {
            // Prefer the normal synchronized setting on ties or noise.
            mode=alternative+2<=reference ? keep_zero : keep_one;
        }
    }
    void spacing(uint64_t stamp,bool continuous,bool slow) {
        if (!continuous) streak=0;
        if (!slow) return;
        if (streak) {
            const auto dt=stamp-recent[(streak-1)%3];
            short_spacing+=dt>=19500000 && dt<=20500000;
            long_spacing+=dt>=39500000 && dt<=40500000;
        }
        if (streak>=3) {
            const auto dt=stamp-recent[streak%3];
            periodic+=dt>=99500000 && dt<=100500000;
        }
        recent[streak++%3]=stamp;
    }
    template<class IO>
    void record(IO& io,FlipChannel& f,unsigned kind,unsigned put_line,unsigned done_line,
                unsigned copy,uint64_t done,bool full,unsigned area=0) {
        const auto scale=io.cycles_per_ms()/1000;
        if (!scale || done<f.posted) return;
        auto us=[&](uint64_t a,uint64_t b)->unsigned {
            if (!a || b<a) return 0;
            const auto elapsed=(b-a)/scale;
            return elapsed>UINT32_MAX ? UINT32_MAX : unsigned(elapsed);
        };
        const unsigned observed=us(last_done,done),wait=us(f.posted,done);
        gap_us=last_stamp && f.last_stamp>last_stamp ? device_gap(f.last_stamp-last_stamp,armed.period) : 0;
        if (last_stamp) {
            if (gap_us) ++valid_gaps;
            else ++invalid_gaps;
        }
        const unsigned gap=gap_us ? gap_us : observed;
        const bool continuous=kind && previous_kind==kind && last_done;
        const bool early=last_done && f.posted>=last_done && us(last_done,f.posted)<3000;
        const bool slow=continuous && gap>=target_us*3/2;
        spacing(f.last_stamp,continuous && gap_us,slow && gap_us);
        ++frames;
        total_wait+=wait;
        total_copy+=copy;
        if (peak_wait<wait) peak_wait=wait;
        if (slow) { ++late; if (early) ++late_ready; }
        if ((f.last_status>>30)==2) ++finished;
        bool capture=false;
        if (mode==trial && trial_rows<6) { ++trial_rows; capture=true; }
        else if (frames>warmup && normal_rows<6) { ++normal_rows; capture=true; }
        else if (slow && slow_rows<6) { ++slow_rows; capture=true; }
        if (capture && used<sizeof(rows)/sizeof(*rows)) rows[used++]={frames,f.present_control(f.front,false),put_line,done_line,
            us(last_put,f.posted),gap,copy,wait,f.last_status,last_stamp ? f.last_stamp-last_stamp : 0};
        const auto before=mode;
        if (full && armed.bands() && !f.saved.present) compare(gap_us,continuous && area==previous_area);
        previous_area=area;
        f.firmware_interval=use_zero();
        if (before!=mode) {
            io.progress("15A interval decision at flip:",frames);
            io.progress("15A interval mode:",mode);
            io.progress("15A reference misses:",reference);
            io.progress("15A trial misses:",alternative);
        }
        last_done=done;
        last_put=f.posted;
        last_stamp=f.last_stamp;
        previous_kind=kind;
    }
    template<class IO> void report(IO& io,bool final) const {
        if (!frames) return;
        io.progress("15A confirmed live flips:",frames);
        io.progress("15A interval mode:",mode);
        io.progress("15A late flip gaps:",late);
        io.progress("15A late with early PUT:",late_ready);
        io.progress("15A mean PUT to confirmation us:",total_wait/frames);
        if (!final) return;
        io.progress("15A comparison samples:",samples);
        io.progress("15A reference misses:",reference);
        io.progress("15A trial misses:",alternative);
        io.progress("15A valid display gaps:",valid_gaps);
        io.progress("15A uncalibrated gaps:",invalid_gaps);
        io.progress("15A slow spacing 20 ms:",short_spacing);
        io.progress("15A slow spacing 40 ms:",long_spacing);
        io.progress("15A third slow gap at 100 ms:",periodic);
        io.progress("15A peak PUT to confirmation us:",peak_wait);
        io.progress("15A mean private CE us:",total_copy/frames);
        io.progress("15A first observed FINISHED:",finished);
        io.checkpoint("Flip frame mpi putLine doneLine putGapUs displayGapUs ceUs waitUs status stampDelta");
        for (unsigned i=0;i<used;++i) {
            const auto& r=rows[i];
            latency::Line row{};
            row.word("Flip"); row.number(r.frame); row.number(r.mpi);
            row.number(r.put_line); row.number(r.done_line); row.number(r.put_gap);
            row.number(r.done_gap); row.number(r.copy); row.number(r.wait);
            row.number(r.status); row.number(r.stamp_delta);
            io.checkpoint(row.text);
        }
    }
};

struct Pacing {
    unsigned period_us=5000;
    unsigned threshold() const {return fast ? period_us*3/2 : (period_us>=10000 ? period_us*6/5 : 12000);}
    // Only consecutive animation frames of the same type. Idle snapshots,
    // fallback and effect transitions break the series.
    uint64_t previous_begin=0,previous_done=0,total_us[4]{},raster_rest=0;
    unsigned within_refresh=0,over_refresh=0,late_refresh=0;
    unsigned previous_kind=0,gaps[5]{},samples[4]{},peak_gap=0;
    unsigned input_late=0,render_late=0,scan_late=0,breaks=0;
    Delays frame{},worst{};
    GapLog* detail=nullptr;
    void (*interval)(unsigned,uint64_t,uint64_t,bool)=nullptr;
    IntervalStats ordinary{},long_gaps{};
    unsigned previous_mhz=0,index=0;
    unsigned late_timer=0,late_gate=0,late_tick=0,late_poll=0,late_upload=0;
    unsigned worst_input=0,worst_prep=0,worst_scan=0;
    bool fast=false;
    void record(unsigned kind,uint64_t begin,uint64_t prepared,uint64_t done,uint64_t per_us,bool upload=false,unsigned display_gap=0) {
        ++index;
        if (kind && kind==previous_kind) {
            const auto gap=display_gap ? display_gap : (done-previous_done)/per_us;
            const unsigned bucket=gap<8000?0:gap<12000?1:gap<17000?2:gap<25000?3:4;
            ++gaps[bucket];
            if (gap>=period_us*4/5 && gap<period_us*6/5) ++within_refresh;
            if (gap>=period_us*6/5) ++over_refresh;
            if (gap>=threshold()) ++late_refresh;
            const auto input=(begin-previous_begin)/per_us;
            const auto prep=(prepared-begin)/per_us;
            const auto scan=(done-prepared)/per_us;
            if (gap>peak_gap) {
                Delays::peak(peak_gap,gap);
                worst=frame;
                worst_input=input;
                worst_prep=prep;
                worst_scan=scan;
            }
            ++samples[kind-1];
            total_us[kind-1]+=gap;
            const bool late=gap>=threshold();
            (late?long_gaps:ordinary).add(frame,previous_mhz);
            if (interval) interval(index,previous_done,done,late);
            if (late) {
                if (detail) detail->append(index,kind,gap,input,prep,scan,frame,previous_mhz);
                if (input>=threshold()) ++input_late;
                if (prep>=(fast?1900u:4000u)) ++render_late;
                if (scan>=(fast?period_us:6000u)) ++scan_late;
                if (frame.timer>=200) ++late_timer;
                if (frame.gate>=200) ++late_gate;
                if (frame.tick>=200) ++late_tick;
                if (frame.poll>=200) ++late_poll;
                if (upload) ++late_upload;
            }
        } else if (previous_kind) ++breaks;
        previous_mhz=frame.mhz;
        previous_begin=begin; previous_done=done; previous_kind=kind;
    }
    template<class IO> void report(IO& io) const {
        const char* labels[]={"15A gaps <8 ms:","15A gaps 8-12 ms:","15A gaps 12-17 ms:",
                              "15A gaps 17-25 ms:","15A gaps >=25 ms:"};
        for (unsigned k=0;k<5;++k) io.progress(labels[k],gaps[k]);
        io.progress("15A gaps near target:",within_refresh);
        io.progress("15A gaps over target:",over_refresh);
        io.progress("15A late threshold us:",threshold());
        io.progress("15A late animation gaps:",late_refresh);
        io.progress("15A peak animated gap us:",peak_gap);
        io.progress("15A series breaks:",breaks);
        io.progress("15A late input:",input_late);
        io.progress("15A late prep:",render_late);
        io.progress("15A late scan:",scan_late);
        io.progress("15A late with upload:",late_upload);
        io.progress("15A late timer:",late_timer);
        io.progress("15A late gate:",late_gate);
        io.progress("15A late tick:",late_tick);
        io.progress("15A late poll:",late_poll);
        io.progress("Worst gap input us:",worst_input);
        io.progress("Worst gap prep us:",worst_prep);
        io.progress("Worst gap scan us:",worst_scan);
        io.progress("Worst gap timer us:",worst.timer);
        io.progress("Worst gap gate us:",worst.gate);
        io.progress("Worst gap tick us:",worst.tick);
        io.progress("Worst gap poll us:",worst.poll);
        ordinary.report(io,false);
        long_gaps.report(io,true);
        if (detail) detail->report(io);
        const char* rates[]={"15A Rainbow mean gap us:","15A alpha mean gap us:",
                             "15A Glass mean gap us:","15A Start mean gap us:"};
        for (unsigned i=0;i<4;++i) if (samples[i]) io.progress(rates[i],total_us[i]/samples[i]);
    }
};
// Adjust waits from the residual spin time, never the total wall time
// (which includes our own sleep). Bound each step to reject isolated stalls.
template<unsigned minimum,unsigned maximum,unsigned step>
struct FenceWait {
    static_assert(minimum && minimum<=maximum && maximum<=1000 && step);
    unsigned us=0;
    unsigned request(unsigned seed) {
        if (!us) us=seed<minimum ? minimum : seed>maximum ? maximum : seed;
        return us;
    }
    void update(unsigned remaining) {
        if (!us) return;
        if (remaining>24) {
            const unsigned delta=(remaining-12)/2;
            us+=delta>step ? step : delta;
            if (us>maximum) us=maximum;
        } else if (remaining<7) {
            const unsigned down=step/4+1;
            us=us>minimum+down ? us-down : minimum;
        }
    }
};
using ShaderWait=FenceWait<40,950,64>;
// Do not carry a fullscreen blur wait into a small window. Small animated
// grids previously polled for their entire dispatch. Keep the tiny path
// immediate and learn residual wait separately for each size and effect.
constexpr unsigned shader_profile(unsigned pixels,unsigned effect) {
    return 4*effect+(pixels<256*1024 ? 0 : pixels<1024*1024 ? 1 : pixels<=2000000 ? 2 : 3);
}
constexpr unsigned shader_seed(unsigned pixels,unsigned effect) {
    if (pixels<64*1024) return 0;
    if (pixels<256*1024) return 40;
    return effect==2 ? 320 : pixels>2000000 ? 155 : 70;
}
// Limit the longer yield to large screen copies. The raster check,
// timeout and readback remain mandatory.
constexpr unsigned band_wait_us(unsigned pixels) {
    return pixels>=1024*1024 ? 90 : pixels>=512*1024 ? 50 : pixels>=128*1024 ? 30 : 0;
}
constexpr unsigned upload_wait_us(unsigned pixels) {
    if (pixels<105000) return 0;
    const unsigned estimate=pixels/1100;
    return estimate<70 ? 0 : estimate>950 ? 950 : estimate;
}
struct Desktop {
    ShaderWait timers[16]{};
    FenceWait<25,210,16> band_timers[3]{};
    unsigned outlines=0,edge_contacts=0,over_budget=0,prep_over=0;
    PhaseLock lock{};
    Pacing pace{};
    Motion copies{};
    FlipChannel flips{};
    unsigned native_frames=0,early_release=0;
    bool last_composed=false;
    FlipTiming flip_timing{};
    // F10 runs with the producer held. The final packed source is still
    // immutable. Copy it back while the confirmed bank remains on screen,
    // before the normal origin UPDATE and notifier detach.
    template<class W,class IO,class Head,class Safe>
    bool stage_origin(W& w,IO& io,Head& head,Safe safe,uint64_t root) {
        const auto bank=flips.front;
        if (!flips.active || !flips.owned || !flips.dirty || flips.failed || !native_frames ||
            bank>1 || flips.pending!=FlipChannel::none || root!=FlipChannel::target_root ||
            next_ce>=channel::limit || !safe() || !flips.idle(io) || !flips.head_ok(io)) return false;
        const auto front=FlipChannel::address(bank);
        if (io.read(FlipChannel::user+0x658)!=unsigned(front>>32) ||
            io.read(FlipChannel::user+0x670)!=(unsigned(front)|5u)) return false;
        const auto cmd=packet(next_ce,{0,0,frame_width,frame_height},false,last_composed);
        if (cmd.count!=16 || cmd.data[8]!=vram::scanout || cmd.data[11]!=vram::display_pitch)
            return false;
        // The destination is off screen, like the private CE copies at startup.
        if (!copies.submit(w,io,head,safe,root,0x400d0003,true,next_ce++,cmd,true) || !safe())
            return false;
        for (unsigned i=0;i<9;++i) {
            const unsigned y=i*(frame_height-1)/8,x=i*(frame_width-1)/8;
            const unsigned pos=(y%4)*frame_stride+x;
            const uint64_t page=(y/4)*span;
            auto* src=w.page(front+page);
            if (!src || src[(y%4)*frame_stride+frame_width]!=(guard^(bank<<16)^y)) return false;
            const unsigned value=src[pos]; // PRAMIN aliases the next page
            auto* dst=w.page(page);
            if (!dst || dst[pos]!=value) return false;
        }
        return true;
    }
    // Each bank needs the union of the changes since it last received
    // a copy. Both start with the gradient, not a valid desktop image.
    using Rect=UploadRect;
    static constexpr Rect screen{0,0,frame_width,frame_height};
    Rect stale[2]{screen,screen};
    unsigned partial_flips=0,overlapped=0,late_pickups=0;
    uint64_t avoided_pixels=0;
    FenceWait<50,950,60> bank_timers[3]{};
    struct Flight {
        Delays work{};
        uint64_t begin=0,prepared=0;
        unsigned put_line=0,kind=0,area=0;
        bool animated_sample=false;
        Rect biggest{};
        damage::Rainbow old{};
    } flight{};
    bool outstanding() const { return flips.active && flips.pending<FlipChannel::original; }

    // On entry the prior CE has retired, so the packed render source is
    // free. Only a confirmed display update releases a scanout bank.
    template<class W,class IO,class Head,class Safe>
    bool queue_flip(W& w,IO& io,Head& head,Safe safe,uint64_t root,bool animate,
                    unsigned x,unsigned y,uint32_t expected,Rect change) {
        const auto bank=flips.free_bank();
        if (bank>1 || !flips.active || root!=FlipChannel::target_root ||
            x>=frame_width || y>=frame_height || !change.valid() ||
            next_ce>=channel::limit) return false;
        // submit() checks both channels before touching the ring and again
        // immediately before PUT. Only local rectangle math precedes it.
        Rect region=stale[bank];
        region.merge(change);
        if (!region.valid()) return false;
        // One CE descriptor, with the original packed and padded strides.
        // Include both endpoints of every touched 128-byte group.
        const auto end=(region.x+region.width+31)&~31u;
        region.x&=~31u;
        region.width=end-region.x;
        if (!region.valid()) return false;
        const auto offset=4*(region.y*frame_stride+region.x);
        const unsigned j=next_ce++;
        auto cmd=packet(j,region,false,animate,true);
        if (cmd.count!=16 || cmd.data[8]!=vram::back+offset || cmd.data[11]!=vram::display_pitch)
            return false;
        cmd.data[8]=vram::candidate_va(bank)+offset;
        const auto pixels=region.pixels();
        const unsigned profile=pixels<512*1024 ? 0 : pixels<2000000 ? 1 : 2;
        const auto nap=pixels<65536 ? 0 : bank_timers[profile].request(profile==2 ? 260 : 80);
        if (!copies.submit(w,io,head,safe,root,0x400d0003,true,j,cmd,true,{},nap)) return false;
        if (nap) bank_timers[profile].update(copies.last_poll);
        pace.frame.stage[Screen].add(copies);
        auto* p=w.page(vram::candidate(root,bank)+(y/4)*span);
        if (!p || p[(y%4)*frame_stride+x]!=expected ||
            p[(y%4)*frame_stride+frame_width]!=(guard^(bank<<16)^y) || !safe()) return false;
        flight.put_line=line(head);
        if (flight.put_line==UINT32_MAX || !flips.post(w,io,bank)) return false;
        stale[bank]={};
        stale[bank^1].merge(change);
        if (pixels<vram::pixels) {
            ++partial_flips;
            avoided_pixels+=vram::pixels-pixels;
        }
        // Nothing below dereferences shared snapshot pixels or descriptors.
        head.release_snapshot();
        ++early_release;
        return true;
    }

    // Finish exactly once, even when the successor is idle or F10 interrupts
    // the pipeline. Restore the successor's independent timing measurements.
    template<class W,class IO,class Head>
    bool finish_flip(W& w,IO& io,Head& head,bool allow_successor=false) {
        if (!outstanding()) return false;
        const auto current=pace.frame;
        pace.frame=flight.work;
        bool deferred=false;
        if (!flips.retire(w,io,head,true,allow_successor ? &deferred : nullptr)) {
            pace.frame=current;
            if (deferred) ++late_pickups;
            return deferred;
        }
        const auto done=io.cycles();
        flip_timing.record(io,flips,flight.kind,flight.put_line,line(head),
                           pace.frame.stage[Screen].elapsed,done,lock.full,flight.area);
        last_composed=prior.valid();
        ++native_frames;
        account(flight.kind,flight.begin,flight.prepared,done,io.cycles_per_ms()/1000,
                flight.animated_sample,prior,flight.old,flight.biggest,flip_timing.gap_us);
        pace.frame=current;
        return true;
    }
    unsigned gr_bell=0,draws=0,animated=0,no_upload=0,uploads=0,next_ce=vram::frames+2;
    damage::Rainbow prior{};
    unsigned retained=0,reused=0;
    uint64_t skipped_pixels=0;
    struct Grid {
        unsigned left,top,right,bottom;
        bool touches(const damage::Tint& pane) const {
            return left<pane.right && pane.left<right && top<pane.bottom && pane.top<bottom;
        }
        bool valid() const {
            return left<right && right<=frame_width && top<bottom && bottom<=frame_height &&
                   !(left%32) && !(right%32);
        }
    };
    // Only a retained opaque layout permits dropping pixels behind a cover.
    // Keep phase coordinates relative to the full client, and include any
    // separate input damage when building the actual dispatch rectangle.
    struct Exposure {
        Grid box{};
        unsigned x=0,y=0;
        bool clipped=false;
    };
    static Exposure exposure(const damage::Rainbow& rain,const damage::Rainbow& old) {
        const Exposure full{{rain.left,rain.top,rain.right,rain.bottom}};
        if (!rain.count || !rain.valid() || !rain.same_area(old) || rain.stack.active ||
            rain.tint.mode || rain.resizing || rain.menu || rain.popup) return full;
        VisibleRegion region{};
        region.rects[region.count++]={int(rain.left),int(rain.top),int(rain.right),int(rain.bottom)};
        for(unsigned i=0;i<rain.count;++i) {
            const auto& c=rain.covers[i];
            if (rain.alpha_rows[i] || !visibility_subtract(&region,{c.left,c.top,c.right,c.bottom}) ||
                !region.count) return full;
        }
        auto r=region.rects[0];
        for(unsigned i=1;i<region.count;++i) {
            const auto& p=region.rects[i];
            if (p.x1<r.x1) r.x1=p.x1;
            if (p.y1<r.y1) r.y1=p.y1;
            if (p.x2>r.x2) r.x2=p.x2;
            if (p.y2>r.y2) r.y2=p.y2;
        }
        const auto& probe=region.rects[0];
        return {{unsigned(r.x1),unsigned(r.y1),unsigned(r.x2),unsigned(r.y2)},
                unsigned(probe.x1),unsigned(probe.y1),
                r.x2-r.x1<int(rain.right-rain.left) || r.y2-r.y1<int(rain.bottom-rain.top)};
    }
    unsigned clipped_frames=0;
    uint64_t clipped_pixels=0;
    unsigned crossing_frames=0,back_uploads=0;
    uint64_t back_bytes=0;
    unsigned overlap=0,slow=0,alpha_frames=0,glass_frames=0,menu_frames=0;
    unsigned layered_frames=0,popup_frames=0,popup_mask=0;
    unsigned extra_grids=0,stack_frames=0,stack_blurs=0,stack_alpha=0,max_blurs=0;
    unsigned stack_intervals=0,stack_late=0,stack_peak=0;
    uint64_t stack_us=0,layer_bytes=0;
    bool layer_slot[vram::frames]{};
    bool bottom_skipped=false,palette_ready=false;
    unsigned app_frames=0,app_idle=0,app_alpha=0,app_blur=0,app_peak=0;
    unsigned retained_passes=0;
    uint64_t app_prep_us=0;
    unsigned fused_frames=0;
    unsigned trimmed_frames=0,overlap_grids=0,layer_clocks=0;
    uint64_t filter_saved=0,descriptor_us=0,layer_mhz=0;
    ShaderWait layer_timers[24]{};
    struct LayerStage {
        uint64_t us=0;
        unsigned grids=0;
    } layer_stage[4]{};
    struct OverlayTiming {
        unsigned frames=0,samples=0,peak=0,late=0;
        uint64_t total=0;
        void add(bool continuous,uint64_t gap,unsigned threshold) {
            ++frames;
            if (!continuous) return;
            ++samples;
            total+=gap;
            if (gap>peak) Delays::peak(peak,gap);
            late+=gap>=threshold;
        }
        template<class IO> void report(IO& io) const {
            io.progress("15A transparent app over pane frames:",frames);
            if (!samples) return;
            io.progress("15A overlay intervals:",samples);
            io.progress("15A overlay mean gap us:",total/samples);
            io.progress("15A overlay peak gap us:",peak);
            io.progress("15A overlay late intervals:",late);
        }
    } overlay_timing{},single_timing{},multi_timing{},order_timing[4]{};
    uint64_t order_wait[4]{};
    unsigned last_sm_mhz=0,clocks=0,low_mhz=~0u,high_mhz=0;
    static unsigned clock_mhz(unsigned cycles,unsigned ns) {
        if (cycles<16384 || cycles>1000000 || ns<2000 || ns>1000000) return 0;
        const unsigned mhz=(cycles*1000u+ns/2)/ns;
        return mhz>=50 && mhz<=5000 ? mhz : 0;
    }
    template<class Window>
    bool read_clock(Window& w,uint64_t root,unsigned probe,bool layered) {
        auto* data=w.page(root+span);
        if (!data) return false;
        const unsigned i=0xfc00/4;
        const unsigned mhz=data[i+2]==probe ? clock_mhz(data[i],data[i+1]) : 0;
        pace.frame.mhz=mhz;
        if (mhz) {
            last_sm_mhz=mhz;
            ++clocks;
            if (layered) { ++layer_clocks; layer_mhz+=mhz; }
            if (mhz<low_mhz) low_mhz=mhz;
            if (mhz>high_mhz) high_mhz=mhz;
        }
        return true;
    }
    static unsigned filtered(const uint32_t* colors,unsigned x) {
        unsigned rb=0,g=0;
        for (unsigned i=0;i<9;++i) {
            const auto v=colors[(x+716+i)%720];
            rb+=v&0xff00ff;
            g+=(v>>8)&255;
        }
        return 0xff000000u|(((rb>>16)/9)<<16)|((g/9)<<8)|((rb&65535)/9);
    }
    static uint32_t backdrop(const damage::Rainbow& rain,unsigned x) {
        const auto& t=rain.tint;
        auto color=[&](unsigned px){return rain.colors[(px+rain.bias+rain.phase)%720];};
        if (t.mode!=2) return color(x);
        unsigned r=0,g=0,b=0;
        for (int dx=-4;dx<=4;++dx) {
            const int xx=int(x)+dx;
            const auto c=color(xx<int(t.left)?t.left:xx>=int(t.right)?t.right-1:unsigned(xx));
            r+=(c>>16)&255; g+=(c>>8)&255; b+=c&255;
        }
        return 0xff000000u|((r/9)<<16)|((g/9)<<8)|(b/9);
    }
    static uint32_t mixed(const damage::Rainbow& rain,unsigned x,unsigned y,const uint32_t* pixels) {
        const auto& t=rain.tint;
        const int radius=t.mode==2 ? 4 : 0;
        const unsigned taps=2*radius+1;
        unsigned vertical[3]{};
        auto clamp=[](int p,unsigned a,unsigned b) { return p<int(a) ? a : p>=int(b) ? b-1 : unsigned(p); };
        for (int dy=-radius;dy<=radius;++dy) {
            const auto sy=clamp(int(y)+dy,t.top,t.bottom);
            unsigned horizontal[3]{};
            for (int dx=-radius;dx<=radius;++dx) {
                const auto sx=clamp(int(x)+dx,t.left,t.right);
                const auto c=sx>=rain.left && sx<rain.right && sy>=rain.top && sy<rain.bottom ?
                    rain.colors[(sx+rain.bias+rain.phase)%720] : pixels[sy*frame_stride+sx];
                for (unsigned k=0;k<3;++k) horizontal[k]+=(c>>(8*k))&255;
            }
            for (unsigned k=0;k<3;++k) vertical[k]+=horizontal[k]/taps;
        }
        return 0xff000000u|(vertical[2]/taps<<16)|(vertical[1]/taps<<8)|(vertical[0]/taps);
    }
    static uint32_t shade(uint32_t color,unsigned factor) {
        uint32_t result=0xff000000;
        for (unsigned shift=0;shift<24;shift+=8) {
            const unsigned p=((color>>shift)&255)*factor+128;
            result|=((p+(p>>8))>>8)<<shift;
        }
        return result;
    }
    static uint32_t expected_pixel(const damage::Rainbow& rain,const uint32_t* shadow,unsigned x,unsigned y) {
        const unsigned base=shadow[y*frame_stride+x];
        if (!rain.valid()) return base;
        if (rain.stack.active) return damage::layer_sample.sample(rain,shadow,x,y,damage::layers);
        if (rain.tint.contains(x,y)) return window_source_over(base,rain.crossing() ?
            mixed(rain,x,y,damage::under.frozen) : backdrop(rain,x));
        if (x<rain.left || x>=rain.right || y<rain.top || y>=rain.bottom) return base;
        const unsigned k=(x+rain.bias)%720;
        auto ref=rain.colors[k],moving=rain.colors[(k+rain.phase)%720];
        for (unsigned i=0;i<rain.count;++i) {
            const auto c=rain.covers[i];
            const int dx=int(x)<c.left ? c.left-int(x) : int(x)>=c.right ? int(x)-c.right+1 : 0;
            if (!dx && int(y)>=c.top && int(y)<c.bottom) return base;
            if (!c.shadow) continue;
            const int yy=int(y)-4;
            const int dy=yy<c.top ? c.top-yy : yy>=c.bottom ? yy-c.bottom+1 : 0;
            const int a=144-dx*dx-dy*dy;
            if (a<=0 || a*a<324) continue;
            ref=shade(ref,255-a*a/324);
            moving=shade(moving,255-a*a/324);
        }
        return base==ref ? moving : base;
    }
    // Only geometry, constants and the signal change on a retired slot
    // using the same program. Validate the entire QMD on every use.
    bool prepare_grid(volatile uint32_t* q,unsigned seq,bool layered,unsigned columns,unsigned rows,
                      const unsigned (&args)[14]) {
        const unsigned slot=seq%vram::frames;
        Qmd desc{};
        desc.build(true,slot,seq,layered);
        desc.words[39]=columns;
        desc.words[40]=rows;
        if (seq<vram::frames || layer_slot[slot]!=layered) {
            for (unsigned k=0;k<96;++k) q[k]=desc.words[k];
        } else {
            q[17]=desc.words[17]; q[18]=desc.words[18];
            q[39]=columns; q[40]=rows;
            ++reused;
        }
        for (unsigned k=0;k<14;++k) q[480+k]=args[k];
        __asm__ volatile("mfence" ::: "memory");
        if (!copies.readback.verify(q,desc.words,96) ||
            !copies.readback.verify(q+480,args,14)) return false;
        layer_slot[slot]=layered;
        return true;
    }
    // Each layer transfer borrows host_back only until its CE fence. No
    // application pointer or mutable compositor page is exposed to the GPU.
    template<class Window,class IO,class Head,class Safe>
    bool render_layers(Window& w,IO& io,Head& head,Safe safe,uint64_t root,const damage::Rainbow& rain,
                       const uint32_t* shadow,unsigned& x,unsigned& y,Grid grid,uint32_t& sample) {
        const auto& s=rain.stack;
        if (!flips.active || !damage::layers.enabled || !damage::under.frozen ||
            root!=FlipChannel::target_root || !s.active || !s.valid()) return false;
        static_assert(damage::Stack::limit==vram::layers && frame_stride==4096 && frame_width==2560);
        const bool fused=damage::layers.fuse_bottom(rain);
        const auto filter=damage::layers.filter(rain);
        const bool trace_first=s.apps && !app_frames;
        if (trace_first) io.progress("15A uncached first app panes:",s.count);
        for (unsigned i=0;i<s.count;++i) {
            const auto& plane=damage::layers.planes[i];
            const auto& rect=s.panes[i];
            auto b=plane.queued;
            if (!plane.frozen) return false;
            if (s.apps!=prior.stack.apps || i>=prior.stack.count || prior.stack.panes[i]!=rect) {
                if (!b.mode || b.left!=rect.left || b.right!=rect.right ||
                    b.top!=rect.top || b.bottom!=rect.bottom) return false;
            }
            if (!i && fused) continue;
            // The bottom VRAM slot can be arbitrarily stale after fusion.
            if (!i && bottom_skipped) b=rect;
            if (!b.mode) continue;
            const Rect r{b.left,b.top,b.right-b.left,b.bottom-b.top};
            if (!r.valid() || b.left<rect.left || b.top<rect.top || b.right>rect.right ||
                b.bottom>rect.bottom) return false;
            for (unsigned row=b.top;row<b.bottom;++row)
                __builtin_memcpy(damage::under.frozen+row*frame_stride+b.left,
                                 plane.frozen+row*frame_width+b.left,r.width*4);
            const unsigned j=next_ce++;
            auto cmd=packet(j,r,true);
            if (cmd.count!=16 || cmd.data[8]!=frame_src+4*(r.y*frame_width+r.x)) return false;
            cmd.data[6]=vram::host_back+4*(r.y*frame_stride+r.x);
            cmd.data[8]=vram::layer_va(i)+4*(r.y*frame_width+r.x);
            __asm__ volatile("mfence" ::: "memory");
            if (!copies.submit(w,io,head,safe,root,0x400d0003,true,j,cmd,true,{},upload_wait_us(r.pixels()))) {
                io.progress("15A layer upload failed at pane:",i+1);
                return false;
            }
            pace.frame.stage[HostUpload].add(copies);
            pace.frame.upload_pixels+=r.pixels(); ++pace.frame.upload_count;
            layer_bytes+=4ULL*r.pixels();
            auto check=[&](unsigned u,unsigned v) {
                const unsigned pos=v*frame_width+u;
                auto* p=w.page(vram::layer_base(root,i)+(pos/(span/4))*span);
                return p && p[pos%(span/4)]==plane.frozen[pos];
            };
            if (!check(b.left,b.top) || !check(b.right-1,b.bottom-1)) {
                io.progress("15A capture mismatch at pane:",i+1);
                return false;
            }
        }
        if (s.count && s!=prior.stack) {
            auto* program=w.page(vram::program_base(root));
            if (!program) return false;
            for (unsigned i=0;i<s.count;++i) {
                const auto& p=s.panes[i];
                auto* dst=program+layer_rects/4+4*i;
                dst[0]=p.left; dst[1]=p.top; dst[2]=p.right; dst[3]=p.bottom;
                __asm__ volatile("mfence" ::: "memory");
                if (dst[0]!=p.left || dst[1]!=p.top || dst[2]!=p.right || dst[3]!=p.bottom) return false;
            }
        }
        // Both axes clamp to the client. All horizontal reads retire before
        // the vertical pass replaces any input. Scratch never aliases scanout.
        // Only descriptor preparation overlaps a running grid. The GPU
        // still sees a distinct guarded fence before each dependent grid.
        static_assert(1+2*vram::layers<=vram::frames);
        // Apps use the regular base grid with an empty Rainbow rectangle.
        // Rebuild every pane from the pinned captures on each changed frame.
        struct Step { unsigned op,first,pixels; } work[1+2*vram::layers]{};
        unsigned passes=1;
        work[0]={0,unsigned(fused),0};
        for (unsigned i=unsigned(fused);i<s.count;++i) {
            if (s.apps && !grid.touches(s.panes[i])) {
                retained_passes+=s.panes[i].mode==1 ? 1 : 2;
                continue;
            }
            if (s.panes[i].mode==1) work[passes++]={3,i+1,0};
            else {
                work[passes++]={1,i+1,0};
                work[passes++]={2,i+1,0};
            }
        }
        unsigned prepared=0;
        const unsigned tag=draws+1;
        static_assert(channel::limit<=(1u<<29));
        auto prepare_through=[&](unsigned end) {
          volatile uint32_t* base=nullptr;
          for (;prepared<end;++prepared) {
            const unsigned step=prepared;
            const unsigned pass=work[step].op,first=work[step].first;
            const auto pane=step ? s.panes[first-1] :
                damage::Tint{1,grid.left,grid.top,grid.right,grid.bottom};
            const bool clipped=filter.saved && first==1 && (pass==1 || pass==2);
            const auto box=clipped && pass==1 ? filter.horizontal : pane;
            const auto input=clipped ? (pass==1 ? pane : filter.vertical) :
                damage::Tint{1,rain.left,rain.top,rain.right,rain.bottom};
            const auto l=box.left&~31u,r=(box.right+31)&~31u;
            if (box.left>=box.right || box.top>=box.bottom || l<grid.left || r>grid.right ||
                box.top<grid.top || box.bottom>grid.bottom) return false;
            const unsigned seq=draws+extra_grids+step,slot=seq%vram::frames;
            if (!base || !(slot%32)) base=w.page(vram::params(root)+(slot/32)*span);
            if (!base) return false;
            auto* q=base+(slot%32)*512;
            const unsigned op=pass|(clipped?4u:0u)|(step?0u:tag<<3);
            const unsigned args[]={input.left,input.top,input.right,input.bottom,rain.phase,rain.bias,s.count,
                                  op,box.left,box.top,box.right,box.bottom,first,l|(box.top<<16)};
            if (!prepare_grid(q,seq,true,(r-l)/32,box.bottom-box.top,args)) {
                io.progress("15A descriptor mismatch at step:",step);
                return false;
            }
            work[step].pixels=(r-l)*(box.bottom-box.top);
          }
          return true;
        };
        if (!prepare_through(1)) return false;
        for (unsigned step=0;step<passes;++step) {
            const unsigned pass=work[step].op,pixels=work[step].pixels;
            const unsigned seq=draws+extra_grids+step,slot=seq%vram::frames;
            auto& timer=layer_timers[shader_profile(pixels,!step && fused ? 5 : pass)];
            const auto seed=shader_seed(pixels,pass==1 || pass==2 ? 2 : 1);
            const auto nap=seed ? timer.request(seed) : 0;
            const unsigned command=vram::frames+3+seq;
            if (trace_first) io.progress("15A first app launching pass:",pass);
            bool pending_ok=true;
            auto ahead=[&] {
                if (prepared>=passes) return;
                const auto begin=io.cycles();
                const unsigned start=prepared;
                // Two descriptors per large base, one per smaller grid.
                const unsigned end=prepared+(!step && pixels>1000000 ? 2 : 1);
                pending_ok=prepare_through(end<passes ? end : passes);
                descriptor_us+=(io.cycles()-begin)/(io.cycles_per_ms()/1000);
                overlap_grids+=prepared-start;
            };
            if (!copies.submit(w,io,head,safe,root,gr_bell,false,command,
                               dispatch(true,slot),false,{},nap,{},ahead)) {
                io.progress("15A failed layer command:",command);
                io.progress("15A failed app scene:",s.apps);
                io.progress("15A failed layer step:",step);
                io.progress("15A failed layer pass:",pass);
                io.progress("15A failed layer pane:",step ? work[step].first : 0);
                io.progress("15A failed layer pixels:",pixels);
                io.progress("15A failed layer slot:",slot);
                return false;
            }
            if (!pending_ok) return false;
            if (trace_first) io.progress("15A first app completed pass:",pass);
            if (nap) timer.update(copies.last_poll);
            layer_stage[pass].us+=copies.last_us;
            ++layer_stage[pass].grids;
            pace.frame.stage[Shader].add(copies);
        }
        bottom_skipped=fused;
        if (!read_clock(w,root,tag,true)) return false;
        if (filter.saved) { ++trimmed_frames; filter_saved+=filter.saved; }
        fused_frames+=fused;
        extra_grids+=passes-1;
        const auto probe=s.count ? s.panes[draws%s.count] :
            damage::Tint{1,rain.left,rain.top,rain.right,rain.bottom};
        x=probe.left+(draws*197u)%(probe.right-probe.left);
        y=probe.top+(draws*113u)%(probe.bottom-probe.top);
        sample=expected_pixel(rain,shadow,x,y);
        auto check=[&](unsigned u,unsigned v){
            const unsigned pos=vram::margin+v*frame_width+u;
            auto* p=w.page(vram::composed_base(root)+pos/(span/4)*span);
            if (!p) { io.checkpoint("15A layer readback mapping failed"); return false; }
            const unsigned actual=p[pos%(span/4)];
            const unsigned expected=u==x && v==y ? sample : expected_pixel(rain,shadow,u,v);
            if (actual==expected) return true;
            io.progress("15A layer mismatch X:",u);
            io.progress("15A layer mismatch Y:",v);
            io.progress("15A layer expected pixel:",expected);
            io.progress("15A layer observed pixel:",actual);
            return false;
        };
        if (!check(x,y)) return false;
        if (s!=prior.stack) for (unsigned i=0;i<s.count;++i) {
            const auto& p=s.panes[i];
            if (!check(p.left,p.top) || !check(p.right-1,p.bottom-1) ||
                !check((p.left+p.right)/2,(p.top+p.bottom)/2)) return false;
        }
        if (s.apps) {
            ++app_frames;
            app_alpha+=s.blurs()<s.count;
            app_blur+=s.blurs()!=0;
            if (s.count>app_peak) app_peak=s.count;
            if (trace_first) io.checkpoint("15A first uncached app pixels verified");
            return safe();
        }
        ++stack_frames;
        stack_blurs+=s.count>=2;
        stack_alpha+=s.alpha!=0;
        if (s.count>max_blurs) max_blurs=s.count;
        return safe();
    }
    template<class Window,class IO,class Head,class Safe>
    bool render(Window& w,IO& io,Head& head,Safe safe,uint64_t root,const damage::Rainbow& rain,
                const uint32_t* shadow,unsigned& x,unsigned& y,Grid grid,uint32_t& sample,const Exposure& visible) {
        const auto& box=visible.box;
        if (!grid.valid() || (!rain.stack.apps && (grid.left>box.left || grid.top>box.top ||
            grid.right<box.right || grid.bottom<box.bottom))) return false;
        if (!gr_bell || !rain.valid() || !safe()) return false;
        if (!rain.stack.apps && !palette_ready) {
            auto* data=w.page(root+span);
            if (!data) return false;
            for (unsigned k=0;k<720;++k) data[palette/4+k]=rain.colors[k];
            __asm__ volatile("mfence" ::: "memory");
            for (unsigned k=0;k<720;++k) if (data[palette/4+k]!=rain.colors[k]) return false;
            // A disjoint read-only table in the private program allocation.
            constexpr unsigned offset=0x8000;
            static_assert(sizeof(rainbow_binary)<=offset && offset+720*4<=span &&
                          vram::va+rainbow_code+offset==0x200148000ULL);
            auto* program=w.page(vram::program_base(root));
            if (!program) return false;
            for (unsigned k=0;k<720;++k) program[offset/4+k]=filtered(rain.colors,k);
            __asm__ volatile("mfence" ::: "memory");
            for (unsigned k=0;k<720;++k)
                if (program[offset/4+k]!=filtered(rain.colors,k)) return false;
            palette_ready=true;
            io.checkpoint("15A Glass filter and palette verified, submitting first Rainbow grid");
        }
        if (rain.stack.active) {
            if (!render_layers(w,io,head,safe,root,rain,shadow,x,y,grid,sample)) {
                io.checkpoint("15A layered transfer, dispatch or pixel mismatch, scanout withheld");
                return false;
            }
        } else {
        // The preceding grid has retired. Only rewrite the rectangle
        // table on a layout change. Its count travels with this grid.
        constexpr unsigned table=palette+720*4;
        static_assert(vram::va+table==0x20000fb40ULL && table+sizeof(rain.covers)<=0xfc00 && 0xfc00+12<=span);
        if (rain.count && (prior.stack.active || !rain.same_covers(prior))) {
            auto* data=w.page(root+span);
            if (!data) return false;
            for (unsigned i=0;i<rain.count;++i) {
                const auto c=rain.covers[i];
                const unsigned args[]={unsigned(c.left),unsigned(c.top),unsigned(c.right),unsigned(c.bottom),c.shadow};
                auto* dst=data+table/4+5*i;
                for (unsigned k=0;k<5;++k) dst[k]=args[k];
                __asm__ volatile("mfence" ::: "memory");
                for (unsigned k=0;k<5;++k) if (dst[k]!=args[k]) return false;
            }
        }
        // All 9D grids retired before live handoff. Reuse their descriptor
        // ring with a fresh 64-bit completion value on every dispatch.
        const unsigned seq=draws+extra_grids,slot=seq%vram::frames;
        auto* base=w.page(vram::params(root)+(slot/32)*span);
        if (!base) return false;
        auto* q=base+(slot%32)*512;
        // The tag distinguishes this dispatch from an old or absent reading.
        const unsigned probe=draws+1;
        const auto& t=rain.tint;
        const unsigned args[]={rain.left,rain.top,rain.right,rain.bottom,rain.phase,rain.bias,rain.count,
                               t.mode|(rain.crossing()?4u:0u),t.left,t.top,t.right,t.bottom,probe,grid.left|(grid.top<<16)};
        static_assert(sizeof(args)==56);
        if (!prepare_grid(q,seq,false,(grid.right-grid.left)/32,grid.bottom-grid.top,args)) return false;
        const unsigned pixels=(grid.right-grid.left)*(grid.bottom-grid.top);
        const unsigned profile=shader_profile(pixels,rain.crossing() && t.mode==2 ? 3 : t.mode);
        const unsigned seed=shader_seed(pixels,t.mode);
        const unsigned nap=seed ? timers[profile].request(seed) : 0;
        if (!copies.submit(w,io,head,safe,root,gr_bell,false,vram::frames+3+seq,
                           dispatch(true,slot),false,{},nap)) return false;
        pace.frame.stage[Shader].add(copies);
        if (nap) timers[profile].update(copies.last_poll);
        if (rain.resizing) ++outlines;
        if (rain.edge_only) ++edge_contacts;
        if (pixels<vram::pixels) { ++retained; skipped_pixels+=vram::pixels-pixels; }
        if (probe && !read_clock(w,root,probe,false)) return false;
        auto matches=[&](unsigned col,unsigned row) {
            const unsigned pos=vram::margin+row*frame_width+col;
            auto* page=w.page(vram::composed_base(root)+pos/(span/4)*span);
            return page && page[pos%(span/4)]==expected_pixel(rain,shadow,col,row);
        };
        x=box.left+(draws*197u)%(box.right-box.left);
        y=box.top+(draws*113u)%(box.bottom-box.top);
        if (visible.clipped && !matches(visible.x,visible.y)) {
            io.checkpoint("15E exposed pixel mismatch, scanout withheld");
            return false;
        }
        if (t.mode) {
            x=t.left+(draws*197u)%(t.right-t.left);
            y=t.top+(draws*113u)%(t.bottom-t.top);
            if (!matches(t.left,y) || !matches(t.right-1,y) || !matches((t.left+t.right)/2,y)) {
                io.checkpoint("11BC tint sample mismatch, scanout withheld");
                return false;
            }
            if (rain.crossing()) {
                // Probe where the sampled backdrop changes source.
                const unsigned sx=t.left>rain.left?t.left:rain.left,sy=t.top>rain.top?t.top:rain.top;
                const unsigned ex=t.right<rain.right?t.right:rain.right,ey=t.bottom<rain.bottom?t.bottom:rain.bottom;
                if (!matches(sx,sy) || !matches(ex-1,ey-1) ||
                    (sx>t.left && !matches(sx-1,sy)) || (sy>t.top && !matches(sx,sy-1)) ||
                    (ex<t.right && !matches(ex,ey-1)) || (ey<t.bottom && !matches(ex-1,ey))) {
                    io.checkpoint("15A mixed Glass seam mismatch, scanout withheld");
                    return false;
                }
                ++crossing_frames;
            }
            if (t.mode==2) ++glass_frames;
            else ++alpha_frames;
        }
        if (rain.menu) ++menu_frames;
        if (rain.popup && rain.popup<=6) {
            ++popup_frames;
            popup_mask|=1u<<(rain.popup-1);
        }
        if (t.mode && rain.count>1u+unsigned(rain.menu)+unsigned(rain.popup!=0)) ++layered_frames;
        sample=expected_pixel(rain,shadow,x,y);
        if (!matches(x,y) || !matches((box.left+box.right)/2,(box.top+box.bottom)/2)) {
            io.checkpoint("15A shader sample mismatch, scanout withheld");
            return false;
        }
        if (draws==app_frames) {
            for (unsigned k=0;k<frame_height;++k)
                if (!matches((k*379)%frame_width,k)) return false;
            io.checkpoint("15A first Rainbow output sampled every row");
        }
        }
        auto* lo=w.page(vram::composed_base(root));
        if (!lo || lo[vram::margin-1]!=guard) return false;
        auto* hi=w.page(vram::composed_base(root)+(vram::frame_pages-1)*span);
        if (!hi || hi[vram::margin]!=guard) return false;
        if (rain.count) ++overlap;
        ++draws;
        return true;
    }
    unsigned inspected=0,shown=0,full=0,peak_upload=0,peak_present=0,slept_ms=0;
    uint64_t uploaded=0,upload_us=0,present_us=0;
    unsigned late_frames=0,split_frames=0,split_slips=0,sparse_uploads=0;
    uint64_t saved_bytes=0;
    unsigned refined=0,mirrored=0,max_uploads=0;
    uint64_t refined_bytes=0,back_reused=0,back_omitted=0,repeat_bytes=0;
    unsigned repeat_copies=0,repeat_frames=0,back_seeds=0;
    // Observe the recurring 11P workload even on frames that met the
    // deadline. Only attribute a client change to a new revision of the
    // same covering window. Never send titles or CPU pointers to the GPU.
    struct GlassUpdates {
        unsigned events=0,periodic=0,late=0,changed=0,moved=0,covered=0;
        unsigned id=0,pid=0,largest=0;
        uint64_t last=0,shader=0;
        Rect bounds{};
        void observe(const damage::Rainbow& r,const damage::Rainbow& old,Rect rect,
                     uint64_t now,unsigned per_us,unsigned cost,bool missed) {
            ++events;
            if (last && now>=last && per_us) {
                const auto us=(now-last)/per_us;
                if (us>=95000 && us<=105000) ++periodic;
            }
            last=now;
            shader+=cost;
            late+=missed;
            moved+=!r.same_area(old);
            bool revision=false,hit=false;
            for(unsigned i=0;i<r.count;++i) {
                const auto& c=r.covers[i];
                const auto& s=r.source[i];
                if (!s.id || c.left>=int(rect.x+rect.width) || c.right<=int(rect.x) ||
                    c.top>=int(rect.y+rect.height) || c.bottom<=int(rect.y)) continue;
                hit=true;
                for(unsigned j=0;j<old.count;++j)
                    if (s.id==old.source[j].id && s.pid==old.source[j].pid &&
                        s.revision && s.revision!=old.source[j].revision) {
                        revision=true;
                        id=s.id; pid=s.pid;
                    }
            }
            changed+=revision;
            covered+=hit;
            if (rect.pixels()>largest) { bounds=rect; largest=rect.pixels(); }
        }
        template<class IO> void report(IO& io) const {
            io.progress("11Q Glass uploads 700-702 KiB:",events);
            if (!events) return;
            io.progress("11Q spacing 95-105 ms:",periodic);
            io.progress("11Q long gaps:",late);
            io.progress("11Q mean shader us:",shader/events);
            io.progress("11Q client overlaps:",covered);
            io.progress("11Q client publication changes:",changed);
            io.progress("11Q geometry changes:",moved);
            io.progress("11Q last changed window:",id);
            io.progress("11Q last changed PID:",pid);
            io.progress("11Q largest upload XY:",(bounds.x<<16)|bounds.y);
            io.progress("11Q largest upload WH:",(bounds.width<<16)|bounds.height);
        }
    } glass_updates{};
    unsigned saved_rows=0,cache_captures=0,cache_hits=0,cache_slices=0;
    uint64_t restored_bytes=0;
    // Two commands per side (local seed plus corrections), desktop
    // transfers, one optional capture, then up to two scan bands. Bound before any submission.
    static constexpr unsigned ce_budget=8+UploadPlan::limit*RowRuns::max_commands+1+2;
    static channel::Packet packet(unsigned j,Rect r,bool upload,bool composed=false,bool offscreen=false,unsigned distance=0,bool restore=false) {
        channel::Packet p{};
        if (!r.valid() || (upload && offscreen)) return p;
        if (restore && (!upload || composed || offscreen || distance)) return p;
        // Repetition is strictly between disjoint, in-bounds rows of
        // the packed input. Never source scanout or the composed image.
        if (distance && (!upload || composed || distance>r.y || distance<r.height)) return p;
        const unsigned packed=(composed ? vram::composed+4*vram::margin : frame_src)+4*(r.y*frame_width+r.x);
        const unsigned padded=4*(r.y*frame_stride+r.x);
        p.emit(channel::method(0x240,3)); p.address(ce_release+4*(j%channel::entries)); p.emit(ce_marker+j);
        p.emit(channel::method(0x400,4));
        p.address(distance ? packed-distance*4*frame_width : upload ? (restore?vram::back:vram::host_snapshot)+padded : packed);
        p.address(upload ? packed : (offscreen ? vram::back : vram::scanout)+padded);
        p.emit(channel::method(0x410,4));
        p.emit(upload && !distance ? vram::display_pitch : 4*frame_width);
        p.emit(upload ? 4*frame_width : vram::display_pitch);
        p.emit(4*r.width); p.emit(r.height);
        p.emit(channel::method(0x300,1)); p.emit(0x38e);
        return p;
    }

    template<class Window,class IO,class Head,class Safe>
    bool upload_back(Window& w,IO& io,Head& head,Safe safe,uint64_t root,
                     const damage::Rainbow& rain,const uint32_t* previous) {
        const auto& t=rain.tint;
        const auto* src=damage::under.frozen;
        if (!src) return false;
        if (!damage::under.queued.mode) return damage::Underlay::same_footprint(rain,prior);
        auto matches=[&](unsigned x,unsigned y) {
            auto* page=w.page(vram::back_base(root)+(y/4)*span);
            return page && page[(y%4)*frame_stride+x]==src[y*frame_stride+x] &&
                page[(y%4)*frame_stride+frame_width]==guard;
        };
        auto transfer=[&](Rect r,bool local) {
            if (!r.valid()) return false;
            const unsigned j=next_ce++;
            channel::Packet p{};
            if (local) p=packet(j,r,false,false,true);
            else {
                const auto offset=4*(r.y*frame_stride+r.x);
                p.emit(channel::method(0x240,3)); p.address(ce_release+4*(j%channel::entries)); p.emit(ce_marker+j);
                p.emit(channel::method(0x400,4));
                p.address(vram::host_back+offset); p.address(vram::back+offset);
                p.emit(channel::method(0x410,4)); p.emit(vram::display_pitch); p.emit(vram::display_pitch);
                p.emit(4*r.width); p.emit(r.height);
                p.emit(channel::method(0x300,1)); p.emit(0x38e);
            }
            __asm__ volatile("mfence" ::: "memory");
            if (!copies.submit(w,io,head,safe,root,0x400d0003,true,j,p,true,{},
                               local?0:upload_wait_us(r.pixels()))) return false;
            pace.frame.stage[HostUpload].add(copies);
            if (local) ++back_seeds;
            else {
                pace.frame.upload_pixels+=r.pixels();
                ++pace.frame.upload_count;
                ++back_uploads;
                back_bytes+=4ULL*r.pixels();
                if (!matches(r.x,r.y) || !matches(r.x+r.width-1,r.y+r.height-1)) return false;
            }
            return true;
        };
        unsigned total=0;
        for (const auto& a:damage::under.sides) {
            if (!a.mode) continue;
            if (a.left<t.left || a.top<t.top || a.right>t.right || a.bottom>t.bottom ||
                a.left>=a.right || a.top>=a.bottom ||
                rain.intersects(a.left,a.top,a.right,a.bottom)) return false;
            const Rect area{a.left,a.top,a.right-a.left,a.bottom-a.top};
            total+=area.pixels();
            Rect patch=area;
            // The packed input and its CPU mirror still describe the
            // *preceding* desktop here. Seed from VRAM only when a small
            // exact patch accounts for every discrepancy, including cursors.
            if (shown && area.pixels()>=131072) {
                Rect diff{};
                for (unsigned y=a.top;y<a.bottom;++y) {
                    const auto base=y*frame_stride;
                    unsigned l=a.left,r=a.right;
                    trim_unchanged(src+base,previous+base,l,r);
                    if (l<r) diff.add(l,r,y);
                    if (diff.pixels()>area.pixels()/2) break;
                }
                if (diff.pixels()<=area.pixels()/2) {
                    if (!transfer(area,true)) return false;
                    patch=diff;
                    back_reused+=4ULL*(area.pixels()-diff.pixels());
                }
            }
            if (patch.height && !transfer(patch,false)) return false;
            if (!matches(a.left,a.top) || !matches(a.right-1,a.bottom-1) ||
                !matches((a.left+a.right)/2,(a.top+a.bottom)/2)) return false;
        }
        const auto& box=damage::under.queued;
        if(!total || total>(box.right-box.left)*(box.bottom-box.top))return false;
        back_omitted+=4ULL*((box.right-box.left)*(box.bottom-box.top)-total);
        return true;
    }

    template<class Window,class IO,class Head,class Safe>
    bool stage_back(Window& w,IO& io,Head& head,Safe safe,uint64_t root) {
        // The last verified preview is the phase-zero gradient. Reuse the
        // live CE queue, retire the fence, then read through PRAMIN.
        if (next_ce!=vram::frames+2 || !safe()) return false;
        const unsigned j=next_ce++;
        const auto cmd=packet(j,{0,0,frame_width,frame_height},false,false,true);
        const auto start=io.cycles();
        if (!copies.submit(w,io,head,safe,root,0x400d0003,true,j,cmd,true)) return false;
        io.progress("15A private CE copy us:",(io.cycles()-start)*1000/io.cycles_per_ms());
        for (unsigned y=0;y<frame_height;y+=4) {
            if (io.expired()) return false;
            auto* p=w.page(vram::back_base(root)+(y/4)*span);
            if (!p) return false;
            for (unsigned i=0;i<4;++i,p+=frame_stride) {
                const unsigned offset=(y+i)*frame_width,x=((y+i)*197)%frame_width;
                if (p[0]!=pixel(offset) || p[x]!=pixel(offset+x) ||
                    p[frame_width-1]!=pixel(offset+frame_width-1) ||
                    p[frame_width]!=guard || p[frame_stride-1]!=guard) {
                    io.progress("15A private buffer mismatch row:",y+i);
                    return false;
                }
            }
        }
        io.checkpoint("15A private 16 KiB pitch verified, 1440 rows and padding sampled");
        return safe();
    }

    // With no crossing Glass, the padded backdrop is idle. Fill it in
    // slices from the packed desktop. Its matching CPU copy belongs to
    // this presenter until the mailbox is released. A new crossing forces
    // Underlay::publish to replace every side sampled by the grid.
    template<class Window,class IO,class Head,class Safe>
    bool save_band(Window& w,IO& io,Head& head,Safe safe,uint64_t root,const uint32_t* previous) {
        constexpr unsigned rows=120;
        static_assert(frame_height%rows==0);
        const Rect r{0,saved_rows,frame_width,rows};
        const unsigned j=next_ce++,pos=r.y*frame_stride;
        auto* frozen=damage::under.frozen;
        const HostMirror mirror{previous+pos,frozen+pos,r.width,r.height};
        if (!copies.submit(w,io,head,safe,root,0x400d0003,true,j,packet(j,r,false,false,true),
                           true,{},0,mirror)) return false;
        pace.frame.stage[HostUpload].add(copies);
        auto matches=[&](unsigned x,unsigned y) {
            auto* page=w.page(vram::back_base(root)+(y/4)*span);
            return page && page[(y%4)*frame_stride+x]==frozen[y*frame_stride+x] &&
                   page[(y%4)*frame_stride+frame_width]==guard;
        };
        if (!matches(0,r.y) || !matches(frame_width-1,r.y+rows-1)) return false;
        ++cache_slices;
        saved_rows+=rows;
        if (saved_rows==frame_height) ++cache_captures;
        return true;
    }

    template<class Window,class IO,class Head,class Safe>
    bool present(Window& w,IO& io,Head& head,Safe safe,uint64_t root,
                 const uint32_t* snapshot,uint32_t* previous,const damage::Rows& rows,const damage::Rainbow& rain={}) {
        const auto rate=io.cycles_per_ms();
        if (!snapshot || !previous || snapshot==previous || !safe() || !rain.stack.valid() ||
            (rain.stack.active && !rain.valid()) ||
            rate<1000 || rate>100000000 || next_ce>channel::limit-ce_budget-vram::layers ||
            uint64_t(draws)+extra_grids+2*vram::layers>=channel::limit-vram::frames-3) return false;
        if constexpr (requires { head.release_snapshot(); io.display_put(0u); }) {
            if (outstanding() && !rain.valid() && !finish_flip(w,io,head)) return false;
        }
        const auto begin=io.cycles();
        pace.fast=lock.full;
        pace.frame={};
        pace.frame.producer(damage::queued_work,damage::queued_begin,begin,rate/1000);
        const auto previous_poll=copies.fence_poll_us;
        ++inspected;
        unsigned left=frame_width,right=0,top=frame_height,bottom=0;
        unsigned sample_x=0,sample_y=0;
        // Retain the previous two-band bounds as a cheap transfer budget.
        Rect halves[2]{};
        for (unsigned y=0;y<frame_height;++y) {
            unsigned l=shown ? rows.left[y] : 0,r=shown ? rows.right[y] : frame_width;
            if (!r) continue;
            if (r>frame_width || l>=r) return false;
            const auto base=y*frame_stride;
            if (shown) {
                trim_unchanged(snapshot+base,previous+base,l,r);
                if (l==r) continue;
            }
            halves[y>=frame_height/2].add(l,r,y);
            sample_x=l; sample_y=y;
            if (l<left) left=l;
            if (r>right) right=r;
            if (y<top) top=y;
            bottom=y+1;
        }
        const bool animate=rain.valid();
        if (!right && damage::layers.captures_unchanged(rain.stack,prior.stack)) {
            // No procedural animation. Retire any already posted bank
            // before releasing this snapshot, even when completely idle.
            if constexpr (requires { head.release_snapshot(); io.display_put(0u); }) {
                if (outstanding() && !finish_flip(w,io,head)) return false;
            }
            ++app_idle;
            return true;
        }
        if (animate && (rain.crossing() || rain.stack.active)) saved_rows=0;
        if (animate && rain.crossing() && !upload_back(w,io,head,safe,root,rain,previous)) {
            io.checkpoint("15A backdrop transfer or readback failed");
            return false;
        }
        if (!right && !animate && !prior.valid()) {
            pace.record(0,begin,begin,begin,rate/1000);
            return true;
        }
        Rect biggest{};
        const bool changed=right!=0;
        if (changed) {
            const Rect whole{left,top,right-left,bottom-top};
            UploadPlan plan{};
            plan.rect[0]=whole;
            plan.pixels=plan.baseline=whole.pixels();
            if (shown) plan=UploadPlan::make(whole,halves,rows,snapshot,previous);
            const auto before_uploads=uploads,before_repeat=repeat_copies;
            if (plan.count>1) {
                ++sparse_uploads;
                saved_bytes+=uint64_t(whole.pixels()-plan.pixels)*4;
            }
            if (plan.pixels<plan.baseline) {
                ++refined;
                refined_bytes+=uint64_t(plan.baseline-plan.pixels)*4;
            }
            auto upload=[&](Rect rect,unsigned distance,bool restore=false) {
                const unsigned j=next_ce++;
                const auto dma_start=io.cycles();
                __asm__ volatile("mfence" ::: "memory");
                const auto pos=rect.y*frame_stride+rect.x;
                const HostMirror mirror{snapshot+pos,previous+pos,rect.width,rect.height};
                const bool overlap=shown && rect.pixels()>=131072;
                if (!copies.submit(w,io,head,safe,root,0x400d0003,true,j,packet(j,rect,true,false,false,distance,restore),
                                   true,{},(distance || restore)?0:upload_wait_us(rect.pixels()),overlap?mirror:HostMirror{})) return false;
                pace.frame.stage[HostUpload].add(copies);
                if (restore) {
                    ++cache_hits;
                } else if (distance) {
                    ++repeat_copies;
                    repeat_bytes+=4ULL*rect.pixels();
                } else {
                    if (rect.pixels()>biggest.pixels()) biggest=rect;
                    pace.frame.upload_pixels+=rect.pixels();
                    ++pace.frame.upload_count;
                    const auto cost=(io.cycles()-dma_start)/(rate/1000);
                    upload_us+=cost;
                    if (cost>peak_upload) peak_upload=cost;
                    uploaded+=4ULL*rect.pixels();
                    if (rect.pixels()==vram::pixels) ++full;
                    ++uploads;
                }
                auto matches=[&](unsigned x,unsigned y) {
                    const unsigned pos=vram::margin+y*frame_width+x;
                    auto* page=w.page(vram::frame_base(root)+pos/(span/4)*span);
                    return page && page[pos%(span/4)]==(restore?damage::under.frozen:snapshot)[y*frame_stride+x];
                };
                if (!matches(rect.x,rect.y) || !matches(rect.x+rect.width-1,rect.y+rect.height-1) ||
                    (sample_x>=rect.x && sample_x<rect.x+rect.width &&
                     sample_y>=rect.y && sample_y<rect.y+rect.height && !matches(sample_x,sample_y))) {
                    io.checkpoint("15A DMA source mismatch, scanout withheld");
                    return false;
                }
                if (!shown) {
                    // Probe every mapped host page before publishing the first frame.
                    for (unsigned y=0;y<frame_height;++y)
                        if (!matches((197*y)%frame_width,y)) return false;
                    auto* lo=w.page(vram::frame_base(root));
                    if (!lo || lo[vram::margin-1]!=guard) return false;
                    auto* hi=w.page(vram::frame_base(root)+(vram::frame_pages-1)*span);
                    if (!hi || hi[vram::margin]!=guard) return false;
                    io.checkpoint("15A first DMA upload sampled all rows, guards intact");
                }
                if (overlap) ++mirrored;
                else mirror.update();
                return true;
            };
            const auto prior_hits=cache_hits;
            for (unsigned i=0;i<plan.count;++i) {
                const auto rect=plan.rect[i];
                // Keep the initial all-row DMA and guard probe intact.
                const auto repeats=shown?RowRuns::find(rect,snapshot):RowRuns{};
                if (saved_rows==frame_height && damage::under.frozen && !repeats.runs[0].height &&
                    rect.pixels()>=384*1024) {
                    const auto patch=UploadPlan::corrections(rect,snapshot,damage::under.frozen);
                    if (patch.pixels<=rect.pixels()/2) {
                        // Validate against the saved image before correcting
                        // all stale pixels, including those outside rows.
                        if (!upload(rect,0,true)) return false;
                        for (unsigned k=0;k<patch.count;++k)
                            if (!upload(patch.rect[k],0)) return false;
                        restored_bytes+=4ULL*(rect.pixels()-patch.pixels);
                        continue;
                    }
                }
                if (!repeats.submit(rect,upload)) return false;
            }
            if (cache_hits!=prior_hits) saved_rows=0;
            if(repeat_copies!=before_repeat)++repeat_frames;
            if(uploads-before_uploads>max_uploads)max_uploads=uploads-before_uploads;
        }
        if (!changed && shown && animate && !rain.stack.active && !rain.crossing() && !rain.tint.mode && !rain.count &&
            !rain.resizing && damage::under.frozen && saved_rows<frame_height &&
            (rain.right-rain.left)*(rain.bottom-rain.top)<vram::pixels/2 &&
            !save_band(w,io,head,safe,root,previous)) {
            io.checkpoint("15A desktop capture failed");
            return false;
        }
        auto include=[&](const damage::Rainbow& area) {
            if (!area.valid() || area.stack.apps) return;
            if (area.left<left) left=area.left;
            if (area.top<top) top=area.top;
            if (area.right>right) right=area.right;
            if (area.bottom>bottom) bottom=area.bottom;
        };
        const auto visible=exposure(rain,prior);
        if (visible.clipped) {
            const auto& box=visible.box;
            if (box.left<left) left=box.left;
            if (box.top<top) top=box.top;
            if (box.right>right) right=box.right;
            if (box.bottom>bottom) bottom=box.bottom;
        } else {
            include(prior);
            include(rain);
        }
        // Only the four-pixel halo around the moving source can change
        // without new backdrop pixels. Retain the rest of a large pane.
        auto extend=[&](const damage::Tint& t,unsigned margin) {
            const unsigned l=t.left>margin?t.left-margin:0,u=t.top>margin?t.top-margin:0;
            const unsigned r=t.right+margin,b=t.bottom+margin;
            if (l<left) left=l;
            if (u<top) top=u;
            if (r>right) right=r>frame_width?frame_width:r;
            if (b>bottom) bottom=b>frame_height?frame_height:b;
        };
        if (rain.stack.apps && prior.stack==rain.stack) {
            // The output already holds this layout. Close damage over
            // intersecting panes, including warp padding and changes in
            // hidden captures. Only wholly disjoint panes can be skipped.
            const auto& s=rain.stack;
            for (unsigned i=0;i<s.count;++i) {
                const auto& q=damage::layers.planes[i].queued;
                if (q.mode) extend(q,0);
            }
            for (unsigned round=0;round<s.count;++round) {
                Grid area{left&~31u,top,(right+31)&~31u,bottom};
                if (!area.valid()) return false;
                for (unsigned i=0;i<s.count;++i)
                    if (area.touches(s.panes[i])) extend(s.panes[i],0);
                if (left>=area.left && right<=area.right && top==area.top && bottom==area.bottom) break;
            }
        } else {
            for (unsigned i=0;i<prior.stack.count;++i) extend(prior.stack.panes[i],0);
            for (unsigned i=0;i<rain.stack.count;++i) extend(rain.stack.panes[i],0);
        }
        if (prior.crossing() && !rain.same_client(prior)) extend(prior.tint,0);
        if (animate && rain.crossing()) {
            if (!rain.same_client(prior)) extend(rain.tint,0);
            else {
                extend({1,rain.left,rain.top,rain.right,rain.bottom},4);
                if (damage::under.queued.mode) extend(damage::under.queued,4);
            }
        }
        Rect change{left,top,right-left,bottom-top};
        uint32_t sample=0;
        if (animate) {
            // Retain the last composed VRAM image. Redraw only the union of
            // changed input, old client and new client, aligned to a warp.
            // Software presentations invalidate the composed surface.
            Grid grid{0,0,frame_width,frame_height};
            // Initialize the entire output on entry. Later updates include
            // both the previous and current pane bounds.
            if (prior.valid() && rain.stack.apps==prior.stack.apps)
                grid={left&~31u,top,(right+31)&~31u,bottom};
            change={grid.left,grid.top,grid.right-grid.left,grid.bottom-grid.top};
            if (visible.clipped) {
                const unsigned full=((rain.right+31)&~31u)-(rain.left&~31u);
                const unsigned area=full*(rain.bottom-rain.top);
                if (area>change.pixels()) {
                    ++clipped_frames;
                    clipped_pixels+=area-change.pixels();
                }
            }
            if (!render(w,io,head,safe,root,rain,snapshot,sample_x,sample_y,grid,sample,visible)) return false;
            if (!pace.frame.upload_count) ++no_upload;
        } else if (!changed) { sample_x=left; sample_y=top; }
        // Present a single immutable source. A tall update is split so
        // each part has at least 780 lines between scans of its last and
        // first row. Never count a half-frame as a completed presentation.
        const auto prepared=io.cycles();
        if ((prepared-begin)/(rate/1000)>=1900) ++prep_over;
        if (rain.stack.apps) app_prep_us+=(prepared-begin)/(rate/1000);
        // App updates are event-driven. Keep idle gaps out of the continuous
        // animation timings and refresh-interval trial.
        const bool animated_sample=animate && !rain.stack.apps && sample!=snapshot[sample_y*frame_stride+sample_x];
        const unsigned kind=!animate || rain.stack.apps ? 0 : rain.menu ? 4 :
            rain.stack.active ? (rain.stack.count ? 3 : 2) : 1+rain.tint.mode;
        if (flips.active) {
            if constexpr (requires { head.release_snapshot(); io.display_put(0u); }) {
                // The new GR fence only covers private packed memory. The
                // previous display notifier must retire before any bank DMA.
                if (outstanding()) {
                    if (!finish_flip(w,io,head)) return false;
                    ++overlapped;
                }
                if (animate!=last_composed) change=screen;
                flight.begin=begin;
                flight.prepared=prepared;
                flight.animated_sample=animated_sample;
                flight.kind=kind;
                flight.area=animate ? (rain.right-rain.left)*(rain.bottom-rain.top) : 0;
                flight.biggest=biggest;
                flight.old=prior;
                prior=rain;
                const auto expected=animate ? sample : snapshot[sample_y*frame_stride+sample_x];
                if (!queue_flip(w,io,head,safe,root,animate,sample_x,sample_y,expected,change)) return false;
                Delays::peak(pace.frame.poll,copies.fence_poll_us-previous_poll);
                flight.work=pace.frame;
                // Never defer the first frame, a nonanimated update or an
                // idle display. Only a published successor can start early.
                if constexpr (requires { head.successor(flight.put_line); }) {
                    if (lock.full && native_frames && animate && head.successor(flight.put_line)) return true;
                }
                return finish_flip(w,io,head,lock.full && native_frames && animate);
            } else return false;
        } else {
            const bool split=bottom-top>frame_height/2;
            const unsigned mid=split ? (top+bottom)/2 : bottom;
            const unsigned first_miss=copies.band_misses;
            uint64_t first_start=0;
            unsigned first_age=0;
            for (unsigned part=0;part<=unsigned(split);++part) {
                const unsigned y0=part?mid:top,y1=part?bottom:mid;
                const ScanBand band{y0,y1-y0};
                if (!band.valid()) return false;
                if constexpr (requires {head.sleep(1u);}) {
                    // Block on the scheduler outside the MMIO scope. Only the
                    // final fraction of a tick requires a precise raster poll.
                    const auto y=line(head);
                    if (y==UINT32_MAX) return false;
                    const unsigned lines=band.wait(y);
                    const unsigned ms=lines/300;
                    if (ms) { head.sleep(ms); slept_ms+=ms; }
                    if constexpr (requires { head.rest(1u); }) {
                        // A tick sleep may resume early. Use one-shot local timers
                        // for the remainder. Reserve ~60 us for queue setup.
                        for (unsigned n=0;n<2;++n) {
                            const auto now=line(head);
                            if (now==UINT32_MAX) return false;
                            const unsigned remaining=band.wait(now);
                            if (remaining<=30) break;
                            const unsigned planned=(remaining-18)*10/3;
                            const unsigned delay=planned>1000?1000:planned;
                            if (!head.rest(delay)) break;
                            pace.raster_rest+=delay;
                        }
                    }
                }
                const Rect region{left,y0,right-left,y1-y0};
                const unsigned step=next_ce++;
                const unsigned seed=band_wait_us(region.pixels());
                auto& timer=band_timers[seed==90?2:seed==50?1:0];
                const unsigned nap=seed?timer.request(seed):0;
                if (!copies.submit(w,io,head,safe,root,0x400d0003,true,step,
                                   packet(step,region,false,animate),false,band,nap)) return false;
                if (nap) timer.update(copies.last_poll);
                pace.frame.stage[Screen].add(copies);
                if (!part) {
                    first_start=copies.band_start;
                    first_age=band.age(copies.start_y);
                } else {
                    ++split_frames;
                    // If the second launch landed a refresh later, each half
                    // can meet its own deadline but show different frame ages.
                    const auto elapsed=(copies.band_start-first_start)/(rate/1000);
                    const unsigned expected=band.rows+band.age(copies.start_y);
                    if (elapsed*300+uint64_t(first_age)*1000>uint64_t(expected+750)*1000)
                        ++split_slips;
                }
                const unsigned sy=sample_y>=y0 && sample_y<y1 ? sample_y : (y0+y1)/2;
                auto* target=w.page((sy/4)*span);
                if (!target || target[(sy%4)*frame_stride+sample_x]!=expected_pixel(rain,snapshot,sample_x,sy) ||
                    !safe()) return false;
            }
            if (copies.band_misses!=first_miss) ++late_frames;
        }
        Delays::peak(pace.frame.poll,copies.fence_poll_us-previous_poll);
        account(kind,begin,prepared,io.cycles(),rate/1000,animated_sample,rain,prior,biggest,0);
        prior=rain;
        return true;
    }
    void account(unsigned kind,uint64_t begin,uint64_t prepared,uint64_t done,unsigned per_us,
                 bool animated_sample,const damage::Rainbow& rain,const damage::Rainbow& old,
                 Rect biggest,unsigned display_gap) {
        if (animated_sample) ++animated;
        ++shown;
        const auto count=rain.stack.blurs()+unsigned(rain.tint.mode==2);
        const auto previous=old.stack.blurs()+unsigned(old.tint.mode==2);
        if (kind && count) {
            auto& timing=count==1 ? single_timing : multi_timing;
            timing.add(pace.previous_kind && (count==1 ? previous==1 : previous>=2),
                display_gap ? display_gap : (done-pace.previous_done)/per_us,pace.threshold());
            const unsigned order=rain.alpha_order();
            if (order && pace.previous_kind && old.alpha_order()==order) {
                order_timing[order-1].add(true,display_gap ? display_gap : (done-pace.previous_done)/per_us,
                                          pace.threshold());
                order_wait[order-1]+=pace.frame.handoff_us;
            }
        }
        if (kind && rain.stack.active && old.stack.active && pace.previous_kind) {
            const auto gap=display_gap ? display_gap : (done-pace.previous_done)/per_us;
            ++stack_intervals; stack_us+=gap;
            stack_late+=gap>=(pace.threshold());
            Delays::peak(stack_peak,gap);
        }
        if (kind && rain.has_alpha_overlay())
            overlay_timing.add(pace.previous_kind==kind && old.has_alpha_overlay(),
                display_gap ? display_gap : (done-pace.previous_done)/per_us,pace.threshold());
        const unsigned kib=(pace.frame.upload_pixels+255)/256;
        if (kind==3 && !rain.crossing() && kib>=700 && kib<=702 && biggest.valid())
            glass_updates.observe(rain,old,biggest,done,per_us,pace.frame.stage[Shader].elapsed,
                pace.previous_kind==kind && (display_gap ? display_gap : (done-pace.previous_done)/per_us)
                    >=(pace.threshold()));
        pace.record(kind,begin,prepared,done,per_us,pace.frame.upload_count!=0,display_gap);
        const auto elapsed=(done-begin)/per_us;
        if (elapsed>=5000) ++over_budget;
        if (elapsed>=10000) ++slow;
        present_us+=elapsed;
        if (elapsed>peak_present) peak_present=elapsed;
    }
    template<class IO>
    void checkpoint(IO& io,bool final=false) const {
        io.progress("15A Rainbow grids:",draws-app_frames);
        if (final) io.progress("15A presents >=10 ms:",slow);
        if (final) io.progress("15A no host upload:",no_upload);
        if (final && draws) io.progress("15A mean shader us:",copies.gr_us/draws);
        io.progress("15A copies:",shown);
        flip_timing.report(io,final);
        // Reserve trace space for shutdown and recovery on the fixed USB log.
        if (!final) return;
        io.progress("15A presents >=5 ms:",over_budget);
        io.progress("15A preparation >=1900 us:",prep_over);
        io.progress("15A snapshot retries:",damage::retry.tried);
        io.progress("15A snapshot recoveries:",damage::retry.recovered);
        io.progress("15A busy snapshot handoffs:",__atomic_load_n(&damage::coalesced,__ATOMIC_RELAXED));
        io.progress("15A resize outline grids:",outlines);
        io.progress("15A edge-only grids:",edge_contacts);
        io.progress("15A crossing grids:",crossing_frames);
        io.progress("15A backdrop uploads:",back_uploads);
        io.progress("15A backdrop KiB:",back_bytes>>10);
        io.progress("12E live flips confirmed:",native_frames);
        io.progress("15A renders before notifier check:",overlapped);
        io.progress("15A pickups during notifier wait:",late_pickups);
        io.progress("15A partial bank copies:",partial_flips);
        io.progress("15A bank copy MiB avoided:",avoided_pixels>>18);
        io.progress("12E early snapshot releases:",early_release);
        io.progress("12E queue wraps:",flips.wraps);
        io.progress("12E waits over 7 ms:",flips.late);
        io.progress("12E notification failures:",flips.failures);
        glass_updates.report(io);
        io.progress("15A saved desktop bands:",cache_slices);
        io.progress("15A saved desktop captures:",cache_captures);
        io.progress("15A saved desktop hits:",cache_hits);
        io.progress("15A desktop restore KiB saved:",restored_bytes/1024);
        io.progress("15A follow-up sleeps:",copies.extra_sleeps);
        io.progress("15A follow-up sleep us:",copies.extra_us);
        io.progress("15A backdrop VRAM seeds:",back_seeds);
        io.progress("15A backdrop reused KiB:",back_reused>>10);
        io.progress("15A backdrop omitted KiB:",back_omitted>>10);
        io.progress("15A repeated row frames:",repeat_frames);
        io.progress("15A repeated row copies:",repeat_copies);
        io.progress("15A repeated row KiB:",repeat_bytes>>10);
        damage::fallbacks.report(io);
        overlay_timing.report(io);
        io.progress("15A app frames:",app_frames);
        io.progress("15A app alpha frames:",app_alpha);
        io.progress("15A app blur frames:",app_blur);
        io.progress("15A app peak panes:",app_peak);
        io.progress("15A app idle skips:",app_idle);
        io.progress("15A app passes avoided:",retained_passes);
        if (app_frames) io.progress("15A app rebuild mean prep us:",app_prep_us/app_frames);
        io.progress("15A layered frames:",stack_frames);
        io.progress("15A with alpha:",stack_alpha);
        io.progress("15A multiple blurs:",stack_blurs);
        io.progress("15A fused bottom:",fused_frames);
        io.progress("15A clipped bottom:",trimmed_frames);
        io.progress("15A filter Mpix avoided:",filter_saved/1000000);
        io.progress("15A descriptors prepared during dispatch:",overlap_grids);
        if (overlap_grids) io.progress("15A mean descriptor us:",descriptor_us/overlap_grids);
        if (layer_clocks) io.progress("15A layered SM MHz:",layer_mhz/layer_clocks);
        const char* counts[]={"15A below intervals:","15A between intervals:","15A above intervals:","15A mixed intervals:"};
        const char* gaps[]={"15A below mean gap us:","15A between mean gap us:","15A above mean gap us:","15A mixed mean gap us:"};
        const char* late[]={"15A below late:","15A between late:","15A above late:","15A mixed late:"};
        const char* waits[]={"15A below handoff us:","15A between handoff us:","15A above handoff us:","15A mixed handoff us:"};
        for (unsigned i=0;i<4;++i) {
            const auto& group=order_timing[i];
            if (!group.samples) continue;
            io.progress(counts[i],group.samples);
            io.progress(gaps[i],group.total/group.samples);
            io.progress(late[i],group.late);
            io.progress(waits[i],order_wait[i]/group.samples);
        }
        const char* stages[]={"15A mean base us:","15A mean horizontal us:","15A mean vertical us:","15A mean alpha us:"};
        for (unsigned i=0;i<4;++i) if (layer_stage[i].grids)
            io.progress(stages[i],layer_stage[i].us/layer_stage[i].grids);
        if (single_timing.samples) {
            io.progress("15A single intervals:",single_timing.samples);
            io.progress("15A single mean gap us:",single_timing.total/single_timing.samples);
            io.progress("15A single late:",single_timing.late);
        }
        if (multi_timing.samples) {
            io.progress("15A multi intervals:",multi_timing.samples);
            io.progress("15A multi mean gap us:",multi_timing.total/multi_timing.samples);
            io.progress("15A multi late:",multi_timing.late);
        }
        io.progress("15A peak panes:",max_blurs);
        io.progress("15A extra grids:",extra_grids);
        io.progress("15A capture KiB:",layer_bytes>>10);
        io.progress("15A intervals:",stack_intervals);
        io.progress("15A late:",stack_late);
        io.progress("15A peak gap us:",stack_peak);
        if (stack_intervals) io.progress("15A mean gap us:",stack_us/stack_intervals);
        lock.report(io);
        pace.report(io);
        io.progress("15A grids with covers:",overlap);
        io.progress("15A animated samples:",animated);
        io.progress("15A retained partial grids:",retained);
        io.progress("15F verified command words:",copies.readback.words);
        io.progress("15F paired reads:",copies.readback.pairs);
        io.progress("15F scalar fallback:",copies.readback.fallback);
        io.progress("15E smaller animation grids:",clipped_frames);
        io.progress("15E occluded megapixels avoided:",clipped_pixels/1000000);
        io.progress("15A skipped megapixels:",skipped_pixels/1000000);
        io.progress("15A reused descriptors:",reused);
        io.progress("15A raster timer requested ms:",pace.raster_rest/1000);
        io.progress("15A fence timer requested ms:",copies.rest_us/1000);
        io.progress("15A raster polling ms:",copies.raster_poll_us/1000);
        io.progress("15A fence polling ms:",copies.fence_poll_us/1000);
        io.progress("15A band fence polling ms:",copies.band_poll_us/1000);
        io.progress("15A shader fence polling ms:",copies.shader_poll_us/1000);
        io.progress("11A valid SM samples:",clocks);
        if (clocks) {
            io.progress("11A estimated minimum SM MHz:",low_mhz);
            io.progress("11A estimated maximum SM MHz:",high_mhz);
        }
        io.progress("11B alpha grids:",alpha_frames);
        io.progress("11C glass grids:",glass_frames);
        io.progress("11B Start grids:",menu_frames);
        if (layered_frames) io.progress("15A app above pane grids:",layered_frames);
        if (popup_frames) {
            io.progress("15A shell popup grids:",popup_frames);
            io.progress("15A shell popup mask:",popup_mask);
        }
        io.progress("15A scan bands:",copies.bands);
        io.progress("15A split frames:",split_frames);
        io.progress("15A split refresh slips:",split_slips);
        io.progress("15A frames near or past scan deadline:",late_frames);
        io.progress("15A sparse uploads:",sparse_uploads);
        io.progress("15A avoided upload KiB:",saved_bytes>>10);
        io.progress("15A improved upload plans:",refined);
        io.progress("15A extra KiB saved vs 11K:",refined_bytes>>10);
        io.progress("15A most desktop uploads per frame:",max_uploads);
        io.progress("15A CPU copies during DMA:",mirrored);
        io.progress("15A requested sleep ms:",slept_ms);
    }
    template<class IO>
    void report(IO& io) const {
        io.progress("10B snapshots checked:",inspected);
        io.progress("10B desktop copies sampled:",shown);
        io.progress("10B full uploads:",full);
        io.progress("10B upload MiB:",uploaded>>20);
        if (!shown) return;
        if (uploads) {
            io.progress("10B mean upload us:",upload_us/uploads);
            io.progress("10B peak upload us:",peak_upload);
        }
        // Native flips copy into a private buffer. No scan bands retire.
        if (copies.bands) {
            io.progress("15A mean CE per band us:",copies.ce_us/copies.bands);
            io.progress("15A peak CE per band us:",copies.ce_max);
        }
        io.progress("10B mean present including wait us:",present_us/shown);
        io.progress("10B peak present us:",peak_present);
    }
};
}
