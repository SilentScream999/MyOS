#pragma once
#include "../src/drivers/gb203_gr_run.h"
#include "../src/drivers/gb203_scanout.h"
#include "gb203_flip_test.h"
#include "../src/drivers/gb203_vblank.h"
#include "../src/gui/window_shadow.h"
#include "../src/gui/window_glass.h"

// Exercise the real queue encoder/decoder. The mock supplies firmware replies
// and synthetic output, never executes the SM120 instructions.
static void graphics_test(Trace seed) {
    {
        namespace v=gr::vb;
        struct Config {
            uint32_t words[64]{};
            uint32_t r32(unsigned i){assert(i<256 && !(i&3));return words[i/4];}
            uint16_t r16(unsigned i){return r32(i&~3u)>>(8*(i&2));}
            void w32(unsigned i,unsigned x){assert(i<256 && !(i&3));words[i/4]=x;}
            void w16(unsigned i,uint16_t x){
                unsigned k=8*(i&2); w32(i&~3u,(r32(i&~3u)&~(65535u<<k))|(unsigned(x)<<k));
            }
        };
        for (unsigned ctl:{0u,128u,256u,384u}) {
            Config cfg{};
            cfg.w32(4,0x100007);cfg.w32(0x34,64);cfg.w32(64,5|(ctl<<16));
            cfg.w32(68,0xfee02000);cfg.w32(72,27);
            const auto original=cfg;
            v::SavedMsi saved{};
            assert(saved.capture(cfg));
            pci_msi::Route route{};
            assert(route.enable(cfg,saved.cap,1,81));
            assert(!v::SavedMsi{}.capture(cfg));
            route.disable(cfg);
            assert(saved.restore(cfg) && !memcmp(&original,&cfg,sizeof(cfg)));
            cfg.w32(64,5|(64<<8));
            assert(!v::SavedMsi{}.capture(cfg));
            cfg.w32(64,5|(96<<8));cfg.w32(96,0x80000011);
            assert(!v::SavedMsi{}.capture(cfg));
        }
        struct Registers {
            unsigned tree=0,src=0,head=0,leaf=0,latch=0,attempts=0;
            unsigned read(unsigned r) {
                return r==v::top?tree:r==v::allow?src:r==v::enable?head:
                       r==v::leaf?leaf:r==v::latch?latch:0;
            }
            void write(unsigned r,unsigned x) {
                if (r==v::top) tree|=x;
                else if (r==v::top_clear) tree&=~x;
                else if (r==v::allow) src|=x;
                else if (r==v::block) src&=~x;
                else if (r==v::enable) head=x;
                else if (r==v::latch) latch&=~x;
                else if (r==v::leaf) leaf&=~x;
                else {assert(r==v::retrigger && x==1);++attempts;}
            }
        };
        for(unsigned test=0;test<7;++test) {
            v::Probe irq{};
            Registers r{};
            r.leaf=8; // unrelated pending signal
            if(test==4)r.tree=1;
            struct Clock {
                Registers& r; v::Probe& irq; unsigned test;
                uint64_t now=0,next=5000;
                uint64_t cycles_per_ms(){return 1000;}
                uint64_t cycles(){
                    now+=10;
                    if(test!=1 && r.tree==v::tree && r.head==2 && r.src==v::bit && now>=next){
                        if(test!=2) {r.leaf|=v::bit;r.latch|=2;}
                        irq.interrupt(r,now);
                        next+=test==3?6000:test==5?16667:5000;
                    }
                    return now;
                }
            } clock{r,irq,test};
            assert(irq.measure(r,clock,test>=5?16667:5000)==(test==0 || test==5));
            assert(r.leaf==8 && !r.src && !r.head && !irq.armed && r.tree==unsigned(test==4));
            assert(r.attempts<=6 && (test!=2 || irq.stray==1));
            assert(test!=4 || !r.attempts);
            irq.interrupt(r,clock.now);
            assert(r.tree==unsigned(test==4));
        }
        gr::Desktop::GlassUpdates stats{};
        damage::Rainbow scene{};
        scene.add_cover({10,10,200,200,0});scene.source[0]={8,19,24};
        auto old=scene;old.source[0].revision=23;
        stats.observe(scene,old,{100,100,600,299},1000,1,345,true);
        stats.observe(scene,scene,{100,100,600,299},101000,1,234,false);
        assert(stats.events==2 && stats.periodic==1 && stats.changed==1 && stats.pid==19 &&
               stats.late==1 && stats.covered==2 && stats.shader==579);
        puts("12E.2 MSI restore, VBlank cadence, timeout, occupied route, stray IRQ and 11Q attribution passed");
    }
    static_assert(!vram::valid_snapshot(0) && !vram::valid_snapshot(0x10001000));
    static_assert(!vram::valid_snapshot((1ULL<<47)-65536));
    static_assert(gr::desktop_hz(5000,true,true)==200);
    static_assert(gr::desktop_hz(5000,false,true)==100);
    static_assert(gr::desktop_hz(5000,true,false)==100);
    static_assert(gr::desktop_hz(16667,true,true)==60);
    static_assert(gr::desktop_hz(16683,true,false)==60);
    static_assert(gr::desktop_hz(6944,true,true)==144 && gr::desktop_hz(8333,true,true)==120);
    static_assert(!gr::desktop_hz(4167,true,true) && !gr::desktop_hz(18000,true,true));
    static_assert(gr::desktop_period(16683,true,true)==16683 && gr::desktop_period(5000,false,true)==10000);
    static_assert(gr::desktop_period(6944,true,false)==13888 && gr::desktop_period(5000,true,true)==5000);
    static_assert(gr::desktop_hz(4950,true,true)==200 && gr::desktop_hz(5050,true,true)==198);
    static_assert(gr::handoff_wait(1,1+3000*4400,3000000,5000)==500);
    static_assert(gr::handoff_wait(1,1+3000*5100,3000000,5000)==160);
    static_assert(!gr::handoff_wait(1,1+3000*7200,3000000,5000));
    for (unsigned t=0;t<8000;++t)
        assert(gr::handoff_wait(1,t+1,1000,5000)<=1000);
    gr::PhaseLock fast{};
    fast.full=true;
    assert(!fast.correction(210,5000,1000,1000,3000000));
    assert(!fast.correction(510,5000,1000,3001000,3000000));
    assert(fast.correction(1499,5000,1,1,3000000)==140);
    assert(fast.correction(700,5000,1,1,3000000)==-140);
    // Both fixed addresses remain live reads. Unsupported routes must
    // still use the movable BAR, including after a device error.
    struct StatusMock {
        unsigned raw=2;
        unsigned read(unsigned reg) {
            assert(reg==0xc00008 || reg==0xc1a00c);
            return raw;
        }
    } registers;
    auto other=[](unsigned reg){assert(reg==0xc01008);return 6u;};
    gr::StatusReader<StatusMock,decltype(other)> reader{registers,other};
    assert(reader(0xc00008)==2 && reader(0xc1a00c)==2);
    registers.raw=~0u;
    assert(reader(0xc00008)==~0u && reader(0xc01008)==6);
    assert(reader.hits==3 && reader.other==1);
    static_assert(gr::band_wait_us(128*1024-1)==0 && gr::band_wait_us(128*1024)==30 &&
                  gr::band_wait_us(512*1024-1)==30 && gr::band_wait_us(512*1024)==50 &&
                  gr::band_wait_us(1024*1024-1)==50 && gr::band_wait_us(2560*720)==90);
    static_assert(gr::upload_wait_us(104999)==0 && gr::upload_wait_us(105000)==95 &&
                  gr::upload_wait_us(2560*1440)==950);
    static_assert(!gr::shader_seed(65535,2) && gr::shader_seed(65536,2)==40 &&
                  gr::shader_seed(524288,2)==320 && gr::shader_seed(2560*1440,0)==155);
    for (unsigned mode=0; mode<3; ++mode) {
        unsigned level=0;
        for (unsigned pixels:{65536u,262144u,1048576u,3686400u})
            assert(gr::shader_profile(pixels,mode)==4*mode+level++);
    }
    {
        damage::Sweep sweep{};
        for (unsigned frame=0;frame<120;++frame) {
            damage::Rows rows{};
            rows.add(9,12,1439);
            sweep.add(rows);
            for (unsigned y=0;y<1440;++y) {
                bool active=y/12==frame;
                assert(rows.right[y]==(active?2560u:y==1439?12u:0u));
                if (active) assert(!rows.left[y]);
            }
        }
        assert(!sweep.row);
        damage::Retry retry{};
        uint64_t stamp=100;
        auto clockNow=[&]{return stamp;};
        auto rest=[&](unsigned us){assert(us==60);stamp+=us;return true;};
        retry.run(100,1,[&]{return stamp<220;},clockNow,rest);
        assert(stamp==220 && retry.tried==1);
        retry.run(220,1,[]{return true;},clockNow,rest);
        assert(stamp==940 && retry.tried==2);
        stamp=1000;
        retry.run(100,1,[]{return true;},clockNow,rest);
        assert(stamp==1000 && retry.tried==2);
        gr::Pacing timing{};
        gr::GapLog details{};
        timing.detail=&details;
        latency::live={};
        latency::live.start(1,1,1,2,true);
        auto* write=latency::live.begin(5000,42,1);
        assert(write);
        write->end=11000;
        latency::live.observe(false,0,42,"RTX trace writer",5000,10700);
        latency::live.observe(true,2,9,nullptr,6400,10800);
        timing.interval=[](unsigned frame,uint64_t start,uint64_t end,bool late) {
            latency::live.interval(frame,start,end,late);
        };
        timing.fast=true;
        timing.frame.mhz=2400;
        timing.record(1,10,12,100,1);
        timing.frame.mhz=1800;
        timing.frame.producer({500,600,750,1,true},100,800,2);
        assert(timing.frame.compose_us==200 && timing.frame.snapshot_us==75 &&
               timing.frame.retry_us==50 && timing.frame.handoff_us==25);
        timing.frame.stage[gr::HostUpload]={200,40};
        timing.frame.stage[gr::Shader]={300,150};
        timing.frame.stage[gr::Screen]={400,110};
        timing.frame.fine(1000,1250,1550,1);
        timing.frame.coarse(1300,1000);
        timing.frame.poll=300;
        timing.frame.upload_pixels=32769;
        timing.frame.upload_count=3;
        timing.record(1,8010,10010,15100,1,true);
        assert(timing.late_timer==1 && timing.late_gate==1 && timing.late_tick==1 &&
               timing.late_poll==1 && timing.late_upload==1);
        assert(timing.worst.timer==250 && timing.worst.gate==300 && timing.worst_input==8000 &&
               timing.worst_prep==2000 && timing.worst_scan==5090);
        assert(details.used==1 && timing.long_gaps.count==1 && timing.long_gaps.drops==1);
        assert(timing.long_gaps.peak_compose==200 && timing.long_gaps.peak_snapshot==75 &&
               timing.long_gaps.partial==1 && timing.long_gaps.panels==1);
        assert(timing.long_gaps.paired==1 && timing.long_gaps.poll[gr::Shader]==150 &&
               timing.long_gaps.elapsed[gr::Screen]==400);
        timing.frame={};
        timing.record(1,16010,16012,20100,1);
        assert(!timing.ordinary.paired && !timing.ordinary.drops && timing.ordinary.count==1);
        timing.frame.mhz=1000;
        timing.record(3,40000,40001,40100,1);
        assert(details.used==1 && timing.breaks==1);
        const auto& locks=latency::live;
        assert(locks.used==details.used && locks.rows[0].frame==details.rows[0].frame);
        assert(locks.late_usb==1 && locks.late_writer==1 && !locks.ordinary_usb);
        assert(locks.rows[0].usb==6000 && locks.rows[0].writer==4300 && locks.rows[0].owner.pid==42);
        latency::live.active=false;
        struct Sink {
            unsigned lines=0;
            void progress(const char*,unsigned v) { assert(v==gr::GapLog::capacity); }
            void checkpoint(const char* row) {
                assert(__builtin_strlen(row)<=120);
                if (++lines==2) assert(!__builtin_strcmp(row,
                    "Gap 2 1 15000 8000 2000 5090 200 300 400 40 150 110 2400 1800 250 300 300 300 129 3"));
            }
        } sink;
        for (unsigned i=0;i<details.capacity+1;++i)
            details.append(~0u,3,100000,~0u,200,500,timing.frame,0);
        assert(details.used==details.capacity && details.rows[1].fields[1]==65535);
        details.report(sink);
        assert(sink.lines==details.capacity+1);
    }
    gr::ShaderWait tune{};
    assert(tune.request(155)==155);
    for (unsigned i=0;i<20;++i) tune.update(10000);
    assert(tune.request(70)==950);
    for (unsigned i=0;i<80;++i) tune.update(0);
    assert(tune.request(70)==40);
    assert(damage::Rainbow::native(true,640,480,640,480));
    assert(!damage::Rainbow::native(true,640,480,630,480));
    assert(!damage::Rainbow::native(false,640,480,640,480));
    damage::Rainbow area{100,100,300,300};
    assert(!area.intersects(0,100,100,120) && !area.intersects(200,300,400,360));
    assert(area.intersects(299,299,350,350) && !area.intersects(110,110,110,220));
    gr::PhaseLock lock{};
    assert(!lock.correction(1220,5000,1000,1000,3000000));
    assert(!lock.correction(20,5000,1000,3001000,3000000));
    assert(lock.correction(0,5000,1000,1000,3000000)==-140);
    assert(lock.correction(550,5000,1000,1000,3000000)==140);
    assert(lock.correction(1250,5000,1000,1000,3000000)==-25);
    assert(!lock.correction(1500,5000,1000,1000,3000000));
    assert(!lock.correction(50,5000,1000,63001000,3000000));
    assert(!lock.correction(50,16667,1000,1000,3000000));
    assert(!lock.correction(50,5000,1000,10,3000000));
    assert(lock.samples==5 && lock.near_target==3 && lock.skipped==4);
    lock.full=lock.native=true;
    assert(!lock.correction(765,5000,1000,1000,3000000));
    assert(!lock.correction(870,5000,1000,1000,3000000,true));
    assert(lock.correction(480,5000,1000,1000,3000000,true)==140);
    assert(!lock.correction(375,5000,1000,10051000,3000000,true));
    assert(lock.correction(210,5000,1000,1000,3000000)==140);
    lock.native=false;
    assert(!lock.correction(210,5000,1000,1000,3000000));
    {
        struct Sink {
            unsigned gaps=0,wait=0,lines=0,rows=0,upload_reports=0;
            void progress(const char* key,unsigned n) {
                assert(!strstr(key,"per band"));
                if (!strcmp(key,"10B mean upload us:")) ++upload_reports;
                if (strstr(key,"late flip gaps")) gaps=n;
                if (strstr(key,"mean PUT")) wait=n;
            }
            void checkpoint(const char* s){
                assert(strlen(s)<=120);
                ++lines;
                if (strstr(s,"Flip ")==s && !strstr(s,"frame")) ++rows;
            }
            uint64_t cycles_per_ms(){return 1000;}
        } sink;
        gr::Desktop native{};
        // A retired slot keeps the layered program only until a switch.
        // Corrupting an invariant word must fail even on the reuse path.
        {
            alignas(8) unsigned q[512]{},args[14]{};
            native.copies.readback.enabled=true;
            assert(native.prepare_grid(q,0,true,32,90,args));
            const auto program=q[32],signal=q[17];
            args[4]=719;
            assert(native.prepare_grid(q,256,true,63,91,args) && native.reused==1);
            assert(q[32]==program && q[17]!=signal && q[39]==63 && q[40]==91 && q[484]==719);
            assert(native.copies.readback.qualified && native.copies.readback.pairs);
            unsigned sample[5]={0,1,2,3,4};
            alignas(8) unsigned check[5]={0,1,2,3,4};
            assert(native.copies.readback.verify(check,sample,5));
            assert(native.copies.readback.verify(check+1,sample+1,4));
            for (auto& word:check) {
                word^=1;
                assert(!native.copies.readback.verify(check,sample,5));
                word^=1;
            }
            q[32]^=1;
            assert(!native.prepare_grid(q,512,true,63,91,args));
            assert(native.prepare_grid(q,768,false,63,91,args) && q[32]!=program);
            assert(native.prepare_grid(q,1024,true,63,91,args) && q[32]==program);
        }
        native.shown=native.native_frames=5426;
        native.report(sink); // 12D.4 F10 crash: zero bands and zero uploads
        assert(!sink.upload_reports);
        native.uploads=1;
        native.checkpoint(sink,true);
        native.report(sink);
        assert(!native.copies.bands && sink.upload_reports==1);
        // Do not dilute overlay timings with transitions or idle periods.
        damage::Rainbow glass{};
        glass.tint={2,0,0,500,500,7};
        assert(glass.add_cover({0,0,500,500,0}));
        auto app=glass;
        assert(app.add_alpha_overlay({5,5,325,270,1},30,false));
        native.pace.fast=true;
        native.account(3,1,2,5000,1,false,app,glass,{},5000);
        native.account(3,5001,5002,10000,1,false,app,app,{},5000);
        native.account(3,10001,10002,45000,1,false,app,app,{},35000);
        native.account(3,45001,45002,50000,1,false,glass,app,{},5000);
        native.account(3,50001,50002,55000,1,false,app,glass,{},5000);
        const auto& overlay=native.overlay_timing;
        assert(overlay.frames==4 && overlay.samples==2 && overlay.total==40000 &&
               overlay.peak==35000 && overlay.late==1);
        assert(native.single_timing.samples==4 && native.single_timing.late==1 &&
               !native.multi_timing.samples);
        overlay.report(sink);
        using Timing=gr::FlipTiming;
        using F=gr::FlipChannel;
        F channel{};
        channel.active=true;
        channel.front=1;
        Timing stats{};
        uint64_t done=0;
        auto frame=[&](unsigned us,unsigned kind=1,unsigned prep=900) {
            channel.posted=done+prep;
            done+=us;
            channel.last_stamp+=us*1000;
            channel.last_status=1u<<30;
            stats.record(sink,channel,kind,305,1495,210,done,true);
        };
        for(unsigned i=0;i<Timing::warmup;++i) frame(5000);
        for(unsigned i=0;i<Timing::window;++i) frame(i%2?5000:10000,1,4000);
        assert(stats.mode==Timing::trial && channel.firmware_interval && stats.reference==80);
        assert(!channel.present_control(0,false) && channel.present_control(F::original,false)==1);
        auto changed=stats,slower=stats,bunched=stats;
        changed.compare(5000,false);
        bunched.compare(0,true);
        for(unsigned i=0;i<Timing::window;++i) slower.compare(10000,true);
        assert(!changed.use_zero() && !slower.use_zero() && !bunched.use_zero());
        for(unsigned i=0;i<Timing::window;++i) frame(5000);
        assert(stats.mode==Timing::keep_zero && stats.late==80 && !stats.late_ready);
        assert(stats.used==18 && stats.frames==Timing::warmup+2*Timing::window);
        assert(stats.valid_gaps==stats.frames-1);
        stats.compare(0,true);
        assert(stats.mode==Timing::keep_one);
        stats.report(sink,true);
        assert(sink.rows==18 && sink.wait && sink.gaps==80);
        Timing even{};
        even.frames=Timing::warmup+1;
        for(unsigned i=0;i<Timing::window;++i) even.compare(5000,true);
        assert(even.mode==Timing::trial);
        for(unsigned i=0;i<Timing::window;++i) even.compare(5000,true);
        assert(even.mode==Timing::keep_one);
        assert(Timing::device_gap(5000032)==5000 && Timing::device_gap(10000000)==10000);
        assert(!Timing::device_gap(1234) && !Timing::device_gap(7500000));
        for(unsigned t:{10,50,90,110,150,190}) even.spacing(uint64_t(t)*1000000,true,true);
        assert(even.short_spacing==1 && even.long_spacing==4 && even.periodic==3);
        puts("12E.2 F10 averages, forced interval comparison, device timing and 100 ms spacing passed");
    }
    gr::Pacing cadence{};
    cadence.record(1,10,15,100,1);
    cadence.record(1,10010,10015,10100,1);
    cadence.record(1,22010,26010,32100,1);
    cadence.record(0,33000,33000,33000,1);
    cadence.record(3,1000000,1000100,1000300,1);
    assert(cadence.samples[0]==2 && cadence.gaps[1]==1 && cadence.gaps[3]==1);
    assert(cadence.input_late==1 && cadence.render_late==1 && cadence.scan_late==1);
    assert(cadence.peak_gap==22000 && cadence.breaks==1 && !cadence.samples[2]);
    gr::Pacing trial{};
    trial.fast=true;
    for (unsigned t:{1u,5001u,11001u,18501u,28501u}) trial.record(1,t,t,t,1);
    assert(trial.within_refresh==1 && trial.over_refresh==3 && trial.late_refresh==2);
    // Every accepted launch must leave its rows untouched by the beam
    // for the entire reserve. Include wrap at both ends of the display.
    for (unsigned h: {1u,37u,719u,720u}) for (unsigned top: {0u,415u,1440-h}) {
        gr::ScanBand b{top,h};
        assert(b.valid());
        for (unsigned y=0;y<1500;++y) {
            const unsigned wait=b.wait(y);
            assert(wait<1500 && !b.wait((y+wait)%1500));
            if (wait) continue;
            assert(b.retired(y,(y+40)%1500,135));
            assert(!b.retired(y,(top+51)%1500,200));
            assert(!b.retired(y,y,5000));
            for (unsigned i=0;i<420;++i) {
                const unsigned scan=(y+i)%1500;
                assert(scan<51+top || scan>=51+top+h);
            }
        }
    }
    assert(!gr::Desktop::packet(258,{2559,1439,2,1},true).count);
    assert(!gr::Desktop::packet(259,{0,1439,1,2},false).count);
    static uint32_t pixels[vram::pixels],backup[vram::pixels];
    struct Mock {
        uint32_t params[9*16384]{},fifo[16384]{};
        unsigned sx=0,sy=0;
        uint32_t* host=nullptr;
        unsigned ce=0,ce_rings=0,phase=0,raster=0;
        WindowTest hw{};
        unsigned read(unsigned reg){return reg==0x1040d8 ? 0xf : hw.read(reg);}
        void display_put(unsigned next){hw.display_put(next);}

        fw::BootBlock queues{};
        uint32_t mem[8][16384]{};
        uint32_t output[vram::frame_pages*16384]{};
        uint32_t program[16384]{};
        uint32_t layer_table[16384]{};
        uint32_t planes[2][2560*128]{};
        uint32_t banks[2][4096*1440]{};
        uint32_t back[vram::console_end/4]{};
        uint32_t surface[vram::frame_pages*16384]{},screen[vram::console_end/4]{};
        unsigned preview_checks=0,limit=~0u;
        void hold_strip() {
            assert(screen[0]==0xff0000ff && screen[1439*4096+2559]==0xffffff00);
            for (unsigned i=0;i<1440;++i) assert(screen[4096*i+2560]==0);
            ++preview_checks;
        }
        unsigned mode=0,rings=0,disable=0,enabled=0;
        unsigned deferred=0;
        uint64_t ticks=0;
        bool expired() {return limit!=~0u && (!limit || !--limit);}
        bool stall_app=false,timeout_logged=false;
        unsigned failed_pass=~0u,failed_command=0,expected_low=0,observed_low=0,sent=0;
        void checkpoint(const char* label) {
            if (stall_app && strstr(label,"fence timeout")) timeout_logged=true;
        }
        unsigned lanes,guards,edges;
        void progress(const char* label,unsigned v) {
            if (stall_app) {
                if (strstr(label,"failed layer pass:")) failed_pass=v;
                if (strstr(label,"failed layer command:")) failed_command=v;
                if (strstr(label,"fence expected low:")) expected_low=v;
                if (strstr(label,"fence observed low:")) observed_low=v;
                if (strstr(label,"doorbell sent:")) sent=v;
            }
            if (strstr(label,"lane mismatch")) lanes=v;
            if (strstr(label,"output guard mismatch")) guards=v;
            if (strstr(label,"release guard mismatch")) edges=v;
        }
        void delay() {}
        uint64_t cycles_per_ms(){return 3000000;}
        uint64_t cycles(){hw.advance();return ticks+=mode==18 ? 300000 : 120000;}
        uint32_t* page(uint64_t p) {
            assert(!(p&65535));
            if (p>=gr::FlipChannel::instance && p<=gr::FlipChannel::notes) return hw.page(p);
            if (p<vram::console_end) return screen+p/4;
            if (p==vram::program_base(0x3e4600000)) return program;
            if (p==vram::layer_table(0x3e4600000)) return layer_table;
            for (unsigned i=0;i<2;++i) {
                auto off=p-vram::layer_base(0x3e4600000,i);
                if (off<sizeof(planes[i])) return planes[i]+off/4;
            }
            for (unsigned i=0;i<2;++i) {
                auto off=p-vram::candidate(0x3e4600000,i);
                if (off<vram::console_end) return banks[i]+off/4;
            }
            const auto target=p-vram::back_base(0x3e4600000);
            if (target<sizeof(back)) return back+target/4;
            const auto off=p-vram::frame_base(0x3e4600000);
            if (off<sizeof(surface)) return surface+off/4;
            const auto out=p-vram::composed_base(0x3e4600000);
            if (out<sizeof(output)) return output+out/4;
            const auto extra=p-vram::params(0x3e4600000);
            if (extra<sizeof(params)) return params+extra/4;
            if (p==0x3e45b0000) return fifo;
            if (p>=gr::pool && p<gr::scratch) return mem[7];
            if (p==0x3e4610000) return mem[5];
            assert(p>=0x3e4590000 && p<=0x3e4600000);
            if (p==0x3e4590000) return mem[7];
            return mem[(0x3e4600000-p)/65536];
        }
        void notify() {
            auto& q=queues.status.header;
            unsigned seq=queues.command.header.write-1;
            auto* cmd=entry(queues.command,seq);
            auto* r=entry(queues.status,q.write);
            unsigned sum=0;
            for (unsigned i=0;i<4096;i+=4) sum^=load(cmd+i);
            assert(!sum && load(cmd+72)==seq-2);
            memcpy(r,cmd,4096);
            put(r+64,0); put(r+68,0);
            auto* v=r+104;
            const bool alloc=load(r+60)==103;
            const auto op=load(r+(alloc?92:88));
            if (op==0x20802068) {
                assert(load(r+84)==subdevice_id && load(r+96)==4);
                if (mode==1) put(r+92,0x56);
                else put(v,0x1000);
            }
            if (op==0x20800a5c) {
                assert(load(r+84)==subdevice_id && load(r+96)==2068);
                put(v,2); put(v+4,2); put(v+12,0x21); put(v+16,0x23);
                put(v+20,176); put(v+28,0x91); put(v+32,0x93);
            }
            if (op==0x20800a32) {
                for (unsigned i=0;i<26;++i) {put(v+8*i,65536); put(v+8*i+4,4096);}
                if (mode==1) put(v+19*8,UINT32_MAX);
                if (mode==2) put(r+72,0);
            }
            if (op==0x20802a08) put(v,0x5000);
            const bool copy=load(r+(alloc?88:84))==gr::ce_channel;
            if (op==0xca6f && copy) {
                auto* a=r+112;
                assert(load(a+128)==13 && wide(a+168)==0x3e45e1600);
                assert(wide(a+8)==0x200030000 && wide(a+144)==vram::ce_inst(0x3e4600000));
                assert(wide(a+216)==0x600000);
            }
            if (op==0xca6f && !copy) {
                auto* a=r+112;
                assert(load(a+128)==1 && (load(a+20)&64));
                const bool golden=load(r+88)==gr::golden;
                assert(load(a+244)==(golden?0x15:0x14));
                assert(wide(a+168)==0x3e45e1000+(golden?512:1024));
            }
            if (op==0x2080012b) {
                bool first=load(v+16)==gr::golden;
                assert(load(v+40)==(first?9:8) && load(v)==1 && load(v+12)==client_id);
                if (first) assert(v[48+7*32+31] && !wide(v+48+7*32+8));
            }
            if (op==0xce97 && mode==3) put(r+96,0x56);
            if (op==0xc36f0108) put(v,mode==4?1:2);
            if (op==0x20800179) {put(v+336,0xd00000);put(v+672,0);}
            if (op==0x20801112) {
                put(v+4,1); put(v+12+44,0xd00000);put(v+12+56,mode==5?0x1234:0xc00000);
            }
            if (op==0xa06f0103 && !copy) {
                if (v[0]) enabled=2;
                else { ++disable; if (mode!=9) enabled=0; }
            }
            if (op==0xc36f0108 && copy) put(v,mode==15?2:3);
            if (op==0x20800179 && load(v)==13) {put(v+336,0xd03400);put(v+672,13);}
            if (op==0x20801112 && enabled) {
                auto* e=v+12;
                put(e+12,13);put(e+44,0xd03400);put(e+56,0xc1a000);
                put(e+16,0x45);put(e+80,1);put(e+64,9);
            }
            if (op==0xa06f0103 && copy) {
                if (v[0]) ce=2;
                else if (mode!=18) ce=0;
            }
            q.read=seq+1; q.write=(q.write+1)%slots;
        }
        // Model the submitted passes over independent mock VRAM. Check the
        // actual descriptors and use the CPU blur implementation for comparison.
        void layered(const unsigned* q,unsigned slot) {
            assert(((q[35]>>8)&511)==34 && ((q[33]>>21)&0x7ff)==32 && (q[43]>>19)==60);
            const bool apps=!q[482];
            const unsigned panes=q[486],pass=q[487]&3,first=q[492],x0=q[493]&65535,y0=q[493]>>16;
            const bool trimmed=q[487]&4;
            assert(!trimmed || (first==1 && (pass==1 || pass==2) && !apps));
            assert(bool(q[487]>>3)==!pass);
            if (!pass) {
                auto* clock=mem[5]+0xfc00/4;
                clock[0]=25000; clock[1]=10000; clock[2]=q[487]>>3;
            }
            assert(panes<=2 && pass<=(apps?3:2) && first<=panes);
            if (apps) assert(panes && !q[480] && !q[481] && !q[482] && !q[483]);
            if (stall_app) { assert(apps && panes==1 && pass==0); return; }
            assert(pass ? first>0 : first<=unsigned(!apps));
            assert(!(x0%32) && x0<=q[488] && x0+32*q[39]>=q[490] && x0+32*q[39]<=2560);
            assert(y0==q[489] && y0+q[40]==q[491] && q[491]<=1440);
            const auto* table=program+0x9000/4;
            const auto* bounds=q+(trimmed && pass==1 ? 480 : 488);
            if (pass) assert(!memcmp(table+4*(first-1),bounds,16));
            for (unsigned y=y0;y<q[491];++y) for (unsigned x=q[488];x<q[490];++x) {
                const unsigned pos=y*2560+x;
                unsigned bg=0xff000000;
                if (trimmed && pass==2 && (x<q[480] || x>=q[482] || y<q[481] || y>=q[483])) {
                    bg=damage::LayerSample::average([&](int d){
                        const unsigned u=damage::LayerSample::clamp(int(x)+d,table[0],table[2]);
                        return mem[5][0xf000/4+(u+q[484]+q[485])%720];
                    });
                } else if (pass==3) bg=output[vram::margin+pos];
                else if (pass) {
                    unsigned sum[3]{};
                    for(int d=-4;d<=4;++d) {
                        int u=int(x)+(pass==1?d:0),v=int(y)+(pass==2?d:0);
                        if(u<int(bounds[0]))u=bounds[0];
                        if(u>=int(bounds[2]))u=bounds[2]-1;
                        if(v<int(bounds[1]))v=bounds[1];
                        if(v>=int(bounds[3]))v=bounds[3]-1;
                        auto color=pass==1?output[vram::margin+2560*v+u]:back[4096*v+u];
                        for(unsigned c=0;c<3;++c)sum[c]+=(color>>(8*c))&255;
                    }
                    for(unsigned c=0;c<3;++c)bg|=(sum[c]/9)<<(8*c);
                    if(pass==1){back[4096*y+x]=bg;continue;}
                } else if(x>=q[480] && x<q[482] && y>=q[481] && y<q[483]) {
                    const unsigned k=(x+q[484]+q[485])%720;
                    bg=mem[5][0xf000/4+k];
                    if(first && x>=table[0] && y>=table[1] && x<table[2] && y<table[3]) {
                        if(x>=table[0]+4 && x+4<table[2]) bg=program[0x8000/4+k];
                        else bg=damage::LayerSample::average([&](int d){
                            unsigned u=damage::LayerSample::clamp(int(x)+d,table[0],table[2]);
                            return mem[5][0xf000/4+(u+q[484]+q[485])%720];
                        });
                    }
                }
                unsigned fg=surface[vram::margin+pos];
                for (unsigned j=panes;j>first;--j) {
                    const auto* a=table+4*(j-1);
                    if(x>=a[0] && y>=a[1] && x<a[2] && y<a[3])fg=planes[j-1][pos];
                }
                const bool outside=!pass && (x<q[480] || x>=q[482] || y<q[481] || y>=q[483]);
                output[vram::margin+pos]=outside ? 0xff000000u|fg : window_source_over(fg,bg);
            }
            mem[5][0xb000/4+4*slot]=q[17];
            mem[5][0xb000/4+4*slot+1]=q[18];
            ++phase;
        }
        void doorbell(unsigned word) {
            if (word==0x400d0003) {
                const unsigned j=ce_rings++;
                assert(ce==2 && enabled==2 && mem[2][gr::ce_put]==(j+1)%512 && fifo[2*(j%512)]==0x31000+(j%480)*128);
                const auto* p=fifo+1024+32*(j%480);
                if (!j) assert(p[1]==0xd000 && p[3]==gr::ce_marker);
                else if (j==1) {
                    assert(p[1]==0xcab5 && p[8]==0x208000 && p[10]==0x9800);
                    for (unsigned i=0;i<1024;++i) mem[5][0x9800/4+i]=surface[vram::margin+i];
                    if (mode==16) mem[5][0x9800/4]^=1;
                } else if (j>=258 && p[8]>=vram::candidate_va(0) &&
                           p[8]<vram::candidate_va(1)+vram::console_end) {
                    const unsigned bank=p[8]>=vram::candidate_va(1);
                    const auto pos=(p[8]-vram::candidate_va(bank))/4;
                    const bool boot=j<=260;
                    if (boot) assert(bank==j-259 && p[6]==vram::host_snapshot);
                    else assert(bank==hw.updates%2 && !hw.pending && !hw.blocked);
                    const unsigned packed=pos/4096*2560+pos%4096;
                    const bool raw=p[6]==gr::frame_src+4*packed;
                    assert(boot || raw || p[6]==vram::composed+4*(vram::margin+packed));
                    const auto* source=boot ? host : (raw ? surface : output)+vram::margin;
                    const auto stride=boot?4096:2560;
                    assert(p[10]==stride*4 && p[11]==16384 && p[12] && !(p[12]%128) && p[13]);
                    assert(!(pos%32) && pos%4096+p[12]/4<=2560 && pos/4096+p[13]<=1440);
                    for(unsigned y=0;y<p[13];++y)
                        memcpy(banks[bank]+pos+4096*y,source+packed+stride*y,p[12]);
                    // Check untouched pixels too, including old positions and stale edges.
                    for(unsigned y=0;y<1440;++y) {
                        assert(!memcmp(banks[bank]+4096*y,source+stride*y,10240));
                        assert(banks[bank][4096*y+2560]==(gr::guard^(bank<<16)^y));
                    }
                } else if (j>=258 && p[8]>=vram::layer_va(0)) {
                    const unsigned idx=(p[8]-vram::layer_va(0))>>24;
                    const unsigned pos=(p[8]-vram::layer_va(idx))/4;
                    assert(idx<2 && p[6]==vram::host_back+(pos/2560*4096+pos%2560)*4);
                    assert(p[10]==16384 && p[11]==10240 && p[12] && p[13] && p[15]==0x38e);
                    assert(pos/2560+p[13]<=128 && pos%2560+p[12]/4<=2560);
                    for (unsigned y=0;y<p[13];++y)
                        memcpy(planes[idx]+pos+2560*y,damage::under.frozen+(p[6]-vram::host_back)/4+4096*y,p[12]);
                } else if (j>=258 && p[6]>=vram::host_back) {
                    const unsigned pos=(p[6]-vram::host_back)/4;
                    assert(p[8]==vram::back+pos*4 && p[10]==16384 && p[11]==16384 && p[15]==0x38e);
                    assert(p[13] && pos/4096+p[13]<=1440 && pos%4096+p[12]/4<=2560);
                    for (unsigned y=0;y<p[13];++y)
                        memcpy(back+pos+4096*y,damage::under.frozen+pos+4096*y,p[12]);
                } else if (j>=258 && p[8]>=vram::back && p[8]<vram::back+vram::console_end) {
                    const unsigned pos=(p[8]-vram::back)/4;
                    assert(p[6]==gr::frame_src+4*(pos/4096*2560+pos%4096));
                    assert(p[10]==10240 && p[11]==16384 && p[15]==0x38e);
                    assert(p[12] && p[13] && pos/4096+p[13]<=1440 && pos%4096+p[12]/4<=2560);
                    if(j==258)assert(!pos && p[12]==10240 && p[13]==1440);
                    for(unsigned y=0;y<p[13];++y)
                        memcpy(back+pos+4096*y,surface+vram::margin+(pos/4096+y)*2560+pos%4096,p[12]);
                } else if (j>=258 && p[6]>=vram::back && p[6]<vram::back+vram::console_end) {
                    const unsigned pos=(p[6]-vram::back)/4;
                    assert(p[8]==gr::frame_src+4*(pos/4096*2560+pos%4096));
                    assert(p[10]==16384 && p[11]==10240 && p[15]==0x38e);
                    assert(p[12] && p[13] && pos/4096+p[13]<=1440 && pos%4096+p[12]/4<=2560);
                    for(unsigned y=0;y<p[13];++y)
                        memcpy(surface+vram::margin+(pos/4096+y)*2560+pos%4096,back+pos+4096*y,p[12]);
                } else if (j>=258 && p[6]>=gr::frame_src && p[6]<gr::frame_src+4*vram::pixels && p[8]<vram::scanout) {
                    assert(p[8]>=gr::frame_src && p[8]<gr::frame_src+4*vram::pixels);
                    const unsigned src=(p[6]-gr::frame_src)/4,dst=(p[8]-gr::frame_src)/4;
                    assert(p[10]==10240 && p[11]==10240 && p[15]==0x38e);
                    assert(p[12] && p[13] && src%2560==dst%2560 && src%2560+p[12]/4<=2560);
                    assert(src/2560+p[13]<=dst/2560 && dst/2560+p[13]<=1440);
                    for(unsigned y=0;y<p[13];++y)
                        memcpy(surface+vram::margin+dst+y*2560,surface+vram::margin+src+y*2560,p[12]);
                } else if (j>=258) {
                    const bool upload=p[6]>=0x4000000 && p[6]<0x6000000;
                    const bool rainbow=p[6]>=0x6008000;
                    assert(host && p[2]==0xd000+4*(j%512) && p[3]==gr::ce_marker+j);
                    assert(p[10]==(upload?16384:10240) && p[11]==(upload?10240:16384));
                    assert(p[15]==0x38e && p[12] && p[12]<=10240 && !(p[12]&3) && p[13] && p[13]<=1440);
                    const unsigned idx=((upload?p[6]:p[8])-(upload?0x4000000:0x2000000))/4;
                    const unsigned packed=((upload?p[8]:p[6])-(rainbow?0x6008000:0x208000))/4;
                    assert(packed==idx/4096*2560+idx%4096);
                    assert(idx%4096+p[12]/4<=2560 && idx/4096+p[13]<=1440);
                    for (unsigned y=0;y<p[13];++y) {
                        auto* frame=(rainbow?output:surface)+vram::margin+packed+2560*y;
                        if (upload) memcpy(frame,host+idx+4096*y,p[12]);
                        else memcpy(screen+idx+4096*y,frame,p[12]);
                    }
                    if (mode==22 && upload) surface[vram::margin]^=1;
                } else {
                    assert((j==phase+1) && p[6]==0x208000 && p[8]==(mode?0x2000000:vram::back));
                    assert(p[10]==10240 && p[11]==16384 && p[12]==10240 && p[13]==1440 && p[15]==0x38e);
                    assert(p[2]==0xd000+4*(j%512) && p[3]==gr::ce_marker+j);
                    const unsigned x=j>=258 ? sx : 197*(j-2)%2560,y=j>=258 ? sy : 113*(j-2)%1440;
                    (mode?screen:back)[y*4096+x]=surface[vram::margin+y*2560+x];
                    if (mode==21) screen[y*4096+x]^=1;
                    if (mode==17) return;
                }
                if (mode==0 && j==261) {
                    deferred=2;
                    return;
                }
                mem[5][0xd000/4+j%512]=gr::ce_marker+j;
                return;
            }
            assert(enabled==2 && word==0x40000002);
            if (rings==3) {
                assert(ce && mem[2][gr::userd_put]==(phase+4)%512);
                if (phase>=256) {
                    if (hw.blocked) {
                        assert(hw.pending && hw.blocked==1);
                        hw.blocked=0; // prior notifier withheld until the new GR doorbell
                    }
                    const unsigned slot=phase%256,seq=phase-256;
                    const auto* q=params+slot*512;
                    assert(mem[1][1024+((phase+3)%480)*32+16]==0x2000400+8*slot);
                    assert(q[15]==0xb000+16*slot && q[17]==0x50c00001+seq && q[18]==0x50c00001);
                    if (q[32]==0x20014400) return layered(q,slot);
                    assert(q[32]==0x20014000 && ((q[35]>>8)&511)==38 && ((q[33]>>21)&0x7ff)==41 && (q[43]>>19)==60);
                    if (q[492]) {
                        auto* clock=mem[5]+0xfc00/4;
                        clock[0]=20000;clock[1]=10000;clock[2]=q[492];
                    }
                    const auto* lut=mem[5]+0xf000/4;
                    // Model the submitted grid only. Uncovered VRAM must
                    // retain the last frame, including on descriptor reuse.
                    const unsigned x0=q[493]&65535,y0=q[493]>>16;
                    assert(!(x0%32) && q[39] && q[40] && x0+32*q[39]<=2560 && y0+q[40]<=1440);
                    // Check omitted pixels independently against the actual
                    // overlap table below. The emulator never redraws them.
                    if (!seq) assert(!x0 && !y0 && q[39]==80 && q[40]==1440);
                    for (unsigned y=y0;y<y0+q[40];++y) {
                        const unsigned pos=vram::margin+y*2560+x0;
                        memcpy(output+pos,surface+pos,32*q[39]*4);
                    }
                    for (unsigned y=q[481];y<q[483];++y)
                        for (unsigned x=q[480];x<q[482];++x) {
                            const unsigned k=(x+q[485])%720,pos=vram::margin+y*2560+x;
                            unsigned ref=lut[k],pixel=lut[(k+q[484])%720];
                            bool covered=false;
                            assert(q[486]<=damage::Rainbow::limit);
                            for (unsigned i=0;i<q[486];++i) {
                                const auto* a=lut+720+i*5;
                                VisibleRect outer{int(a[0]),int(a[1]),int(a[2]),int(a[3])};
                                if (int(x)>=outer.x1 && int(x)<outer.x2 && int(y)>=outer.y1 && int(y)<outer.y2)
                                    covered=true;
                                if (a[4]) {
                                    unsigned factor=255-window_shadow_alpha(outer,x,y);
                                    ref=gr::Desktop::shade(ref,factor);
                                    pixel=gr::Desktop::shade(pixel,factor);
                                }
                            }
                            if (x<x0 || x>=x0+32*q[39] || y<y0 || y>=y0+q[40]) {
                                assert(covered && !q[487]);
                                continue;
                            }
                            if (q[487] && x>=q[488] && y>=q[489] && x<q[490] && y<q[491]) {
                                unsigned rgb=0xff000000;
                                for (unsigned shift=0;shift<24;shift+=8) {
                                    unsigned sum=0;
                                    for (int dx=-4;dx<=4;++dx) {
                                        int xx=int(x)+(q[487]==2?dx:0);
                                        if (xx<int(q[488])) xx=q[488];
                                        if (xx>=int(q[490])) xx=q[490]-1;
                                        sum+=(lut[(xx+q[485]+q[484])%720]>>shift)&255;
                                    }
                                    rgb|=(sum/9)<<shift;
                                }
                                if(q[487]==2 && x>=q[488]+4 && x+4<q[490])
                                    assert(program[0x8000/4+(x+q[485]+q[484])%720]==rgb);
                                output[pos]=window_source_over(surface[pos],rgb);
                                continue;
                            }
                            output[pos]=!covered && surface[pos]==ref ? pixel : surface[pos];
                        }
                    if (q[487]&4) {
                        // Independent model of the mixed taps using the CE
                        // destination, limited to the submitted grid.
                        for (unsigned y=q[489];y<q[491];++y)
                            for (unsigned x=q[488];x<q[490];++x) {
                                if (x<x0 || y<y0 || x>=x0+32*q[39] || y>=y0+q[40]) continue;
                                const auto index=vram::margin+2560*y+x;
                                const int radius=q[487]==6?4:0;
                                unsigned rgb=0xff000000;
                                for (unsigned s=0;s<24;s+=8) {
                                    unsigned v=0;
                                    for (int dy=-radius;dy<=radius;++dy) {
                                        unsigned h=0;
                                        int sy=int(y)+dy;
                                        if (sy<int(q[489])) sy=q[489];
                                        if (sy>=int(q[491])) sy=q[491]-1;
                                        for (int dx=-radius;dx<=radius;++dx) {
                                            int sx=int(x)+dx;
                                            if (sx<int(q[488])) sx=q[488];
                                            if (sx>=int(q[490])) sx=q[490]-1;
                                            const bool moving=sx>=int(q[480]) && sx<int(q[482]) &&
                                                              sy>=int(q[481]) && sy<int(q[483]);
                                            const auto c=moving?lut[(sx+q[484]+q[485])%720]:back[sy*4096+sx];
                                            h+=(c>>s)&255;
                                        }
                                        v+=h/(2*radius+1);
                                    }
                                    rgb|=(v/(2*radius+1))<<s;
                                }
                                output[index]=window_source_over(surface[index],rgb);
                            }
                    }
                    mem[5][0xb000/4+4*slot]=q[17];
                    mem[5][0xb000/4+4*slot+1]=q[18];
                    ++phase;
                    return;
                }
                const auto* q=params+phase*512;
                assert(mem[1][1024+(phase+3)*32+16]==0x2000400+8*phase);
                assert(q[15]==0xb000+16*phase && q[17]==0x509d0001+phase && q[18]==0x509d0001);
                assert(q[480]==phase+1 && q[32]==0x20000700);
                const unsigned i=197*phase%2560+2560*(113*phase%1440);
                surface[vram::margin+i]=gr::pixel(i,phase+1);
                // Intermediate preview frames are sparse in the mock. The
                // private copy consumes the entire final gradient.
                if (phase+1==vram::frames)
                    for (unsigned k=0;k<vram::pixels;++k)
                        surface[vram::margin+k]=gr::pixel(k,phase+1);
                mem[5][0xb000/4+4*phase]=q[17];
                mem[5][0xb000/4+4*phase+1]=q[18];
                ++phase;
                return;
            }
            const auto* p=mem[1]+1024+rings*32;
            assert(mem[2][0x148c/4]==rings+1 && mem[1][rings*2]==0x11000+rings*128);
            if (!rings++) {
                assert(p[2]==2 && p[1]==36864);
                if (mode!=6) mem[5][p[1]/4]=p[3];
                return;
            }
            assert(p[0]==0x20012000 && p[1]==0xcec0 && p[18]==9);
            if (rings==3) {
                const auto* q=mem[5]+0x3400/4;
                assert(p[16]==0x2000034 && q[9]==0x100d && q[15]==0x5100 && q[16]==2);
                assert(q[32]==0x20000600 && q[39]==80 && q[40]==1440 && q[41]==1);
                assert(((q[35]>>8)&511)==14 && q[17]==0x509c0002 && q[18]==0x509c0001);
                mem[5][0x5100/4]=q[17];
                if (mode!=13) mem[5][0x5100/4+1]=q[18];
                if (mode==0 || mode>=15)
                    for (unsigned i=0;i<vram::pixels;++i) surface[vram::margin+i]=gr::pixel(i);
                if (mode==14) mem[5][0x5100/4-1]^=1;
                return;
            }
            assert(p[16]==0x2000030);
            const auto* q=mem[5]+0x3000/4;
            assert(q[9]==0x100d && q[17]==0x509b0002 && q[18]==0x509b0001);
            assert(q[32]==0x20000100 && q[34]==0x10020 && q[39]==1 && q[40]==1 && q[41]==1);
            assert(q[15]==0x5000 && q[16]==2);
            for (unsigned i=0;i<32;++i) mem[5][4096+i]=0x50800000+i*0x10101;
            if (mode==7) mem[5][4096+14]^=1;
            if (mode==8) mem[5][4095]^=1;
            if (mode!=10) {mem[5][5120]=q[17];mem[5][5121]=q[18];}
            if (mode==11 || mode==12) mem[5][5121]=0;
            if (mode==12) {
                mem[5][4096+31]^=1;
                mem[5][4096+47]^=1;
                mem[5][5122]^=1;
            }
        }
    };
    static Mock m;
    static uint32_t shadow[vram::console_end/4],previous[vram::console_end/4];
    static damage::Rows changes;
    for (unsigned n=0;n<=23;++n) {
        m.lanes=m.guards=m.edges=~0u;
        m.ce=m.ce_rings=m.phase=m.raster=0;
        m.queues=b;
        m.mode=n; m.rings=m.disable=m.enabled=0;
        auto t=seed;
        t.graphics.isolated=true;
        t.vram.snapshot_pa=0x180000000ULL;
        t.vram.scan_pair=!n;
        m.host=shadow;
        assert(gr::rpc(m.queues,m,t,gr::ctrl(subdevice_id,0x20802068,4),[](uint8_t*){})==State::answered);
        assert(n==1 ? t.graphics.status==0x56 : load(t.graphics.response)==0x1000);
        assert(gr::rpc(m.queues,m,t,gr::ctrl(subdevice_id,gr::irq_query,gr::irq_bytes),[](uint8_t*){})==State::answered);
        gr::DisplayRoutes routes{};
        auto* irq=t.graphics.response;
        assert(!routes.decode(irq,2067) && routes.decode(irq,2068));
        assert(routes.display.seen && routes.low.seen && routes.display.stall==0x21 &&
               routes.display.nonstall==0x23 && routes.low.stall==0x91 && routes.low.nonstall==0x93);
        put(irq+20,2);
        assert(!routes.decode(irq,2068) && !routes.display.seen);
        put(irq,129);
        assert(!routes.decode(irq,2068));
        auto st=gr::rpc(m.queues,m,t,gr::ctrl(subdevice_id,gr::query,1664),[](uint8_t*){});
        if (n==2) {assert(st==State::invalid_message && t.graphics.pending); continue;}
        assert(st==State::answered);
        gr::Plan plan{};
        if (n==1) {assert(!plan.build(t.graphics.response));continue;}
        assert(plan.build(t.graphics.response));
        assert(plan.stage(m,m,t) && vram::check(t,m,true));
        assert(m.mem[0][20512/4]==uint32_t(vram::params(t.vram.root)+0x81));
        // Walk the installed PD0 rather than relying on the encoder's
        // expected PTEs. Leave the whole tail of the last table unmapped.
        auto entry64=[&](unsigned offset) {
            assert(offset<=65528 && !(offset&7));
            return uint64_t(m.mem[0][offset/4])|(uint64_t(m.mem[0][offset/4+1])<<32);
        };
        assert(entry64(12288+8*16)==(t.vram.root+16384+0x12));
        for (unsigned j=0;j<256;++j) {
            const auto directory=16400+j/32*16;
            const auto table=entry64(directory);
            assert((table&255)==0x12 && !entry64(directory+8));
            assert(table>t.vram.root && table<t.vram.root+65536);
            const auto addr=entry64((table&~255ULL)-t.vram.root+(j%32)*8);
            assert(addr==(j<226 ? vram::frame_base(t.vram.root)+j*65536+0x81 : 0));
            if (addr) assert(addr>vram::console_end && addr<t.vram.root-7*65536);
        }
        assert(entry64(20480+20*8)==vram::program_base(t.vram.root)+0x81);
        assert(!entry64(20480+19*8) && !entry64(20480+21*8));
        assert(!memcmp(m.program,gr::rainbow_binary,sizeof(gr::rainbow_binary)));
        assert(!memcmp(m.program+4096,gr::layer_binary,sizeof(gr::layer_binary)));
        for (unsigned j=9;j<256;++j) {
            if (!n && j>=128 && j<192) {
                assert(entry64(16384+j*16)==vram::layer_table(t.vram.root)+(j-128)*256+0x12);
                for (unsigned k=0;k<32;++k) {
                    const unsigned idx=(j-128)*32+k,slot=idx/256,page=idx%256;
                    const uint64_t leaf=m.layer_table[idx*2]|(uint64_t(m.layer_table[idx*2+1])<<32);
                    assert(leaf==(page<225?vram::layer_base(t.vram.root,slot)+page*65536+0x81:0));
                    if (leaf) assert(leaf>gr::scratch+(1u<<28) && leaf<vram::layer_table(t.vram.root));
                }
                continue;
            }
            if (!n && ((j>=96 && j<108) || (j>=112 && j<124))) {
                unsigned bank=(j-96)/16,slot=(j-96)%16,pt=57344+4096*bank;
                assert(entry64(16384+j*16)==t.vram.root+pt+slot*256+0x12);
                for (unsigned k=0;k<32;++k) {
                    unsigned pg=32*slot+k;
                    assert(entry64(pt+pg*8)==(pg<360 ? vram::candidate(t.vram.root,bank)+pg*65536+0x81:0));
                }
                continue;
            }
            if (j>=80 && j<92) {
                assert(entry64(16384+j*16)==t.vram.root+53248+(j-80)*256+0x12);
                for (unsigned k=0;k<32;++k) {
                    unsigned slot=(j-80)*32+k;
                    assert(entry64(53248+slot*8)==(slot<360 ? t.vram.snapshot_pa+vram::console_end+slot*65536+0xed : 0));
                }
                continue;
            }
            if (j>=64 && j<76) {
                assert(entry64(16384+j*16)==t.vram.root+49152+(j-64)*256+0x12);
                for (unsigned k=0;k<32;++k) {
                    unsigned slot=(j-64)*32+k;
                    assert(entry64(49152+slot*8)==(slot<360 ? vram::back_base(t.vram.root)+slot*65536+0x81 : 0));
                }
                continue;
            }
            if (j>=48 && j<56) {
                assert(entry64(16384+j*16)==t.vram.root+45056+(j-48)*256+0x12);
                for (unsigned k=0;k<32;++k) {
                    unsigned slot=(j-48)*32+k;
                    assert(entry64(45056+slot*8)==(slot<226 ? vram::composed_base(t.vram.root)+slot*65536+0x81 : 0));
                }
                continue;
            }
            if (j>=32 && j<44) {
                assert(entry64(16384+j*16)==t.vram.root+40960+(j-32)*256+0x12);
                for (unsigned k=0;k<32;++k) {
                    unsigned slot=(j-32)*32+k;
                    assert(entry64(40960+slot*8)==(slot<360 ? t.vram.snapshot_pa+slot*65536+0xed : 0));
                }
                continue;
            }
            if (j<16 || j>=28) { assert(!entry64(16384+j*16)); continue; }
            assert(entry64(16384+j*16)==t.vram.root+36864+(j-16)*256+0x12);
            for (unsigned k=0;k<32;++k) {
                unsigned slot=(j-16)*32+k;
                assert(entry64(36864+slot*8)==(slot<360 ? slot*65536+0x81 : 0));
            }
        }
        assert(plan.leaf(0)==0x340000091 && !plan.leaf(8191));
        t.vram.prepared=true;
        for (unsigned i=0;i<3;++i) {
            t.vram.verified=true;
            assert(vram::submit(m.queues,m,t)==State::answered && t.vram.completed==i+1);
        }
        t.vram.verified=true;
        bool pass=false;
        auto bar=[](unsigned reg)->unsigned {
            if (reg==0xc1a00c) return m.ce;
            if (reg==0x68a064) return 0x05dc0aa0;
            if (reg==0x68a06c) return 0x0033006f;
            if (reg==0x68a070) return 0x05d30a6f;
            if (reg==0x616330) return m.mode==19 || (m.raster++%3)==0 ? 600 : 1494;
            if (reg==0x616334) return m.mode==20 ? 2720 : 50;
            assert(reg==0xc00008);return m.enabled;
        };
        gr::Motion motion{};
        motion.private_preview=!n;
        if (!n) {
            motion.splash=shadow;
            for (unsigned i=0;i<4096*1440;++i) m.screen[i]=shadow[i]=0xff001100+i;
        }
        auto animate=[&](auto call,unsigned bell,auto& samples) {
            if (n==9) return true;
            auto& c=t.caps;
            c.classes=4;c.oclass[1]=0xa06c;c.oclass[2]=0xca6f;c.oclass[3]=0xcab5;
            c.engines=1;c.engine[0]=13;
            auto live=[&](auto ready) {
                if (n==23) {
                    // An asynchronous display error must stop live rendering,
                    // but must not hide the CE and GR disable replies behind it.
                    auto& q=m.queues.status.header;
                    auto* error=entry(m.queues.status,q.write);
                    assert(q.write==t.read);
                    memset(error,0,page);
                    put(error+40,1); put(error+48,version); put(error+52,signature);
                    put(error+56,header+error_log_bytes); put(error+60,0x1006);
                    put(error+80,56);
                    q.write=(q.write+1)%slots;
                    const auto sent=t.requests;
                    assert(poll(m.queues,m,t,true,true)==State::display_fault);
                    assert(t.display_faults==1 && t.read==q.write && t.requests==sent);
                    assert(gr::rpc(m.queues,m,t,fifo_ops[enable_step],
                        [](uint8_t* data){data[0]=1;})==State::failed);
                    assert(t.requests==sent && !t.graphics.pending);
                    return false;
                }
                if (n && n!=22) return true;
                gr::Desktop desktop{};
                struct Head {
                    decltype(bar)& reader;
                    unsigned sleeps=0,y=600,released=0;
                    bool pipeline=false,late=false;
                    bool queued_successor() { return pipeline && late; }
                    bool successor(unsigned) {
                        if (!pipeline) return false;
                        assert(m.hw.pending);
                        m.hw.blocked=1;
                        return !late;
                    }
                    void release_snapshot(){assert(m.hw.pending); ++released;}
                    unsigned operator()(unsigned reg) {
                        if (reg==0x616330) return y=(y+12)%1500;
                        return reader(reg);
                    }
                    bool rest(unsigned us) {
                        assert(us && us<=1000);
                        y=(y+us*3/10)%1500;
                        if (m.deferred && !--m.deferred)
                            m.mem[5][0xd000/4+261]=gr::ce_marker+261;
                        m.ticks+=us*3000;
                        return true;
                    }
                    void sleep(unsigned ms) {
                        assert(ms>=1 && ms<=5);
                        sleeps+=ms;
                        y=(y+ms*300)%1500;
                        m.ticks+=ms*3000000;
                    }
                } head{bar};
                damage::Rainbow rain{};
                desktop.gr_bell=bell;
                if (!n) {
                    assert(motion.check_gradient(m,m,t.vram.root,pixels,true));
                    assert(desktop.stage_back(m,m,head,ready,t.vram.root));
                    assert(!desktop.stage_back(m,m,head,ready,t.vram.root));
                    for(unsigned cls:{0xca70u,0xca7du,0xca7eu}) {
                        assert(t.caps.classes<100);
                        t.caps.oclass[t.caps.classes++]=cls;
                    }
                    for (unsigned y=0;y<1440;++y) {
                        for (unsigned x=0;x<2560;++x) assert(backup[y*2560+x]==0xff001100+y*4096+x);
                        memcpy(shadow+y*4096,backup+y*2560,10240);
                    }
                    assert(gr::stage_pair(desktop,m,m,head,ready,t,shadow));
                    for (unsigned i=0;i<4096*1440;++i) assert(m.screen[i]==0xff001100+i);
                    assert(gr::FlipChannel::check_origin(m,m,head,ready,shadow));
                    shadow[0]^=1;
                    assert(!gr::FlipChannel::check_origin(m,m,head,ready,shadow));
                    shadow[0]^=1;
                    window_test(t);
                    for(unsigned bank=0;bank<2;++bank) {
                        auto draft=gr::FlipDraft::build(vram::candidate(t.vram.root,bank));
                        assert(draft.valid(t.vram.root,bank) && !draft.valid(t.vram.root,1-bank));
                        for(auto& word:draft.words) {
                            word.value^=1;
                            assert(!draft.valid(t.vram.root,bank));
                            word.value^=1;
                        }
                    }
                }
                auto show=[&] {return desktop.present(m,m,head,ready,t.vram.root,shadow,previous,changes,rain);};
                m.sx=0;m.sy=1439;
                for (unsigned y=0;y<1440;++y)
                    for (unsigned x=0;x<4096;++x)
                        shadow[y*4096+x]=x<2560 ? 0x80000000u+y*2560+x : 0xdeadbeef;
                if (n==22) { assert(!show() && !desktop.shown && m.ce_rings==259); return false; }
                assert(show() && desktop.full==1 && desktop.shown==1);
                assert(!m.deferred && desktop.copies.extra_sleeps==1 && desktop.copies.extra_us==250);
                for (unsigned j=0;j<vram::pixels;++j)
                    assert(m.surface[vram::margin+j]==0x80000000u+j);
                assert(!previous[2560] && !previous[1439*4096+2560]);
                assert(m.surface[vram::margin-1]==gr::guard && m.surface[vram::margin+vram::pixels]==gr::guard);
                assert(show() && desktop.shown==1);
                for (unsigned i=0;i<1100;++i) {
                    m.sx=(i*421)%2560;m.sy=(i*179)%1440;
                    changes.add(m.sx,m.sx+1,m.sy);
                    shadow[m.sy*4096+m.sx]=0xff000001+i;
                    assert(show() && desktop.shown==i+2);
                    assert(m.screen[m.sy*4096+m.sx]==0xff000001+i);
                    changes.right[m.sy]=0;
                }
                assert(desktop.copies.bands==1102 && desktop.split_frames==1 && !desktop.late_frames && desktop.uploaded==4*(vram::pixels+1100));
                assert(head.sleeps>0 && desktop.slept_ms==head.sleeps);
                uint32_t colors[720];
                for (unsigned i=0;i<720;++i) colors[i]=0xff000000+i/2;
                rain={100,40,300,80,0,620,colors};
                for (unsigned y=40;y<80;++y) {
                    changes.add(100,300,y);
                    for (unsigned x=100;x<300;++x) shadow[4096*y+x]=colors[x-100];
                }
                shadow[50*4096+127]=0xffffffff;
                for (unsigned i=0;i<1050;++i) {
                    rain.phase=(3*i+1)%720;
                    assert(show());
                    assert(m.screen[50*4096+127]==0xffffffff);
                    assert(m.screen[48*4096+256]==colors[(156+rain.phase)%720]);
                    if (!i) changes={};
                }
                assert(desktop.retained==1049 && desktop.reused==1050-vram::frames);
                assert(desktop.copies.rest_us && desktop.pace.raster_rest);
                assert(desktop.animated>1000 && desktop.no_upload==1049 && desktop.draws==1050);
                rain={400,40,600,80,119,320,colors};
                for (unsigned y=40;y<80;++y) {
                    changes.add(100,600,y);
                    for (unsigned x=100;x<300;++x) shadow[4096*y+x]=0xff234567;
                    for (unsigned x=400;x<600;++x) shadow[4096*y+x]=colors[x-400];
                }
                assert(show() && m.screen[48*4096+256]==0xff234567 &&
                       m.screen[48*4096+500]==colors[219]);
                // A matching palette pixel inside the window stays opaque.
                // Its shadow must move with Rainbow up to the very last column.
                rain.count=1;
                rain.covers[0]={500,44,560,76,1};
                const auto shadow_color=[&](unsigned phase) {
                    return gr::Desktop::shade(colors[(99+phase)%720],
                        255-window_shadow_alpha({500,44,560,76},499,54));
                };
                shadow[54*4096+499]=shadow_color(0);
                changes.add(499,501,54);
                assert(show() && desktop.overlap==1);
                assert(m.screen[54*4096+499]==shadow_color(119));
                assert(m.screen[54*4096+500]==colors[100]);
                changes={};
                rain.phase=290;
                assert(show() && m.screen[54*4096+499]==shadow_color(290));
                rain.edge_only=true;
                rain.covers[0]={600,44,650,76,1};
                shadow[54*4096+499]=colors[99];
                changes.add(499,500,54);
                assert(show() && m.screen[54*4096+500]==colors[390]);
                assert(desktop.edge_contacts==1);
                rain.edge_only=false;
                assert(desktop.clocks==desktop.draws && desktop.clocks && desktop.low_mhz==2000 && desktop.high_mhz==2000);
                assert(desktop.pace.frame.mhz==2000);
                const auto& stages=desktop.pace.frame.stage;
                assert(stages[gr::Shader].elapsed && stages[gr::Screen].elapsed);
                assert(desktop.pace.frame.poll==stages[gr::HostUpload].poll+
                       stages[gr::Shader].poll+stages[gr::Screen].poll);
                assert(!gr::Desktop::clock_mhz(100,0) && !gr::Desktop::clock_mhz(~0u,8000));
                // Compare the independent CPU blur with moving, clipped GPU tint.
                rain.covers[0]={510,43,557,65,0};
                rain.tint={1,510,46,557,65,8};
                rain.menu=true;
                uint32_t reference[47*19],tint[47*19];
                for (unsigned y=0;y<19;++y) for (unsigned x=0;x<47;++x) {
                    const unsigned i=y*47+x;
                    tint[i]=i%3==0 ? 0 : i%3==1 ? 0x241c2024 : 0xff102030;
                    shadow[(46+y)*4096+510+x]=tint[i];
                    changes.add(510,557,46+y);
                    reference[i]=colors[(110+x+rain.phase)%720];
                }
                assert(show() && desktop.alpha_frames==1 && desktop.menu_frames==1);
                for (unsigned i=0;i<47*19;++i)
                    assert(m.screen[(46+i/47)*4096+510+i%47]==window_source_over(tint[i],reference[i]));
                changes={};
                rain.tint.mode=2;
                rain.menu=false;
                GlassOverlay layer{tint,47,19,47,47,19,0,0};
                window_glass_blur(reference,47,47,19,&layer);
                assert(show() && desktop.glass_frames==1);
                for (unsigned i=0;i<47*19;++i)
                    assert(m.screen[(46+i/47)*4096+510+i%47]==reference[i]);
                // Replay an opaque XRGB app over Glass, then each popup,
                // dismissal and app removal through the real DMA planner.
                const auto bare=rain;
                for(unsigned step=0;step<9;++step){
                    rain=bare;
                    if(step<8) assert(rain.add_cover({524,48,550,61,0}));
                    if(step<7) assert(rain.add_panel({514,50,531,63,0},step));
                    for(unsigned y=46;y<65;++y){
                        changes.add(510,557,y);
                        for(unsigned x=510;x<557;++x){
                            auto& p=shadow[y*4096+x];
                            p=tint[(y-46)*47+x-510];
                            if(step<8 && x>=524 && x<550 && y>=48 && y<61)p=0x123456;
                            if(step<7 && x>=514 && x<531 && y>=50 && y<63)p=0xabcdef-step;
                        }
                    }
                    rain.seal_opaque((uint8_t*)shadow,4096*4,510,46,557,65);
                    assert(show());
                    for(unsigned y=46;y<65;++y)for(unsigned x=510;x<557;++x){
                        unsigned want=reference[(y-46)*47+x-510];
                        if(step<8 && x>=524 && x<550 && y>=48 && y<61)want=0xff123456;
                        if(step<7 && x>=514 && x<531 && y>=50 && y<63)want=0xffabcdef-step;
                        assert(m.screen[y*4096+x]==want);
                    }
                    changes={};
                }
                assert(desktop.layered_frames==8 && desktop.popup_mask==63 && desktop.popup_frames==6);
                // Cross all four edges. The first frame uploads the desktop,
                // the second changes phase only, then one underlying pixel changes.
                static uint32_t under[4096*1440],frozen[4096*1440];
                damage::under.pixels=under;
                damage::under.frozen=frozen;
                auto prev=rain;
                rain.left=519;rain.top=52;rain.right=542;rain.bottom=60;
                for (unsigned y=0;y<19;++y) {
                    unsigned line[2560]{};
                    for (unsigned x=0;x<47;++x)
                        line[510+x]=0xff000000|((y*7919123+x*389811)&0xffffff);
                    damage::under.capture(rain,line,0,2560,46+y);
                }
                for (unsigned pass=0;pass<4;++pass) {
                    rain.resizing=pass==1;
                    rain.phase=(rain.phase+71)%720;
                    if (pass==2) {
                        unsigned line[2560]{};
                        line[518]=0xff332211;
                        damage::under.capture(rain,line,518,519,51);
                    }
                    if (pass==3) rain.tint.mode=1;
                    damage::under.publish(rain,prev);
                    if (pass==1 || pass==3) assert(!damage::under.queued.mode);
                    if (pass==2) assert((damage::under.queued==damage::Tint{1,518,51,519,52}));
                    prev=rain;
                    assert(show() && desktop.crossing_frames==pass+1);
                    for (unsigned y=0;y<19;++y) for (unsigned x=0;x<47;++x) {
                        const auto sx=x+510,sy=y+46;
                        reference[y*47+x]=sx>=519 && sx<542 && sy>=52 && sy<60 ?
                            colors[(sx+rain.bias+rain.phase)%720] : under[sy*4096+sx];
                    }
                    if (pass<3) window_glass_blur(reference,47,47,19,&layer);
                    else for (unsigned i=0;i<47*19;++i) reference[i]=window_source_over(tint[i],reference[i]);
                    for (unsigned i=0;i<47*19;++i)
                        assert(m.screen[(46+i/47)*4096+510+i%47]==reference[i]);
                }
                assert(desktop.outlines==1);
                assert(desktop.copies.band_poll_us && desktop.copies.shader_poll_us);
                assert(desktop.copies.band_poll_us+desktop.copies.shader_poll_us<=desktop.copies.fence_poll_us);
                assert(desktop.back_uploads==5 && desktop.back_bytes==4*(47*19-23*8+1));
                assert(desktop.back_omitted==4*23*8);
                damage::under={};
                rain.count=rain.limit+1;
                assert(!rain.valid());
                rain={0,0,2560,1440,719,0,colors};
                changes.full();
                for (unsigned y=0;y<1440;++y)
                    for (unsigned x=0;x<2560;++x) shadow[y*4096+x]=colors[x%720];
                const auto before_full=desktop.uploaded;
                assert(show());
                assert(desktop.repeat_copies==6 && desktop.repeat_frames==1);
                assert(desktop.uploaded-before_full==4*2560*32 && desktop.repeat_bytes==4*2560*(1440-32));
                for (unsigned y=0;y<1440;++y)
                    for (unsigned x=0;x<2560;++x) assert(m.screen[y*4096+x]==colors[(x+719)%720]);
                changes={};
                rain={};
                assert(show() && m.screen[48*4096+256]==colors[256]);
                // Distant desktop damage uses two tiny uploads and one
                // presentation. Neither the gap nor row padding is uploaded.
                const auto bytes=desktop.uploaded;
                changes.add(0,1,0); shadow[0]^=1;
                changes.add(2559,2560,1439); shadow[1439*4096+2559]^=1;
                assert(show() && desktop.sparse_uploads==1 && desktop.uploaded==bytes+8);
                assert(desktop.mirrored && desktop.pace.frame.upload_count==2);
                assert(m.screen[0]==shadow[0] && m.screen[1439*4096+2559]==shadow[1439*4096+2559]);
                assert(desktop.split_frames==4 && desktop.copies.bands==desktop.shown+4);
                changes={};
                // Two narrow stripes on the same rows stay separate through
                // the real DMA encoder, cache updates and display readback.
                const auto before_stripes=desktop.uploaded;
                for (unsigned y=80;y<480;++y) {
                    changes.add(0,2560,y);
                    shadow[y*4096]^=1;
                    shadow[y*4096+2559]^=1;
                }
                assert(show() && desktop.uploaded==before_stripes+3200 && desktop.refined);
                assert(desktop.pace.frame.upload_count==2 && desktop.pace.frame.upload_pixels==800);
                for (unsigned y=80;y<480;++y) {
                    assert(!memcmp(shadow+y*4096,previous+y*4096,2560*4));
                    assert(!memcmp(shadow+y*4096,m.screen+y*4096,2560*4));
                }
                changes={};
                // Seed a desktop backdrop from VRAM before replacing the
                // foreground. An isolated changed pixel still needs host DMA.
                assert(!gr::Desktop::packet(1,{5,1,7,10},true,false,false,1).count);
                assert(!gr::Desktop::packet(1,{5,1,7,1},true,false,false,2).count);
                assert(!gr::Desktop::packet(1,{5,1,7,1},false,false,false,1).count);
                damage::under.pixels=under;
                damage::under.frozen=frozen;
                damage::Rainbow mixed{0,405,2560,900,0,0,colors};
                mixed.tint={2,25,5,2200,800,37};
                assert(mixed.add_cover({25,0,2200,800,0}));
                for(unsigned y=5;y<800;++y)
                    damage::under.capture(mixed,previous+y*4096,25,2200,y);
                under[217*4096+777]^=15;
                damage::under.publish(mixed,{});
                const auto before_back=desktop.back_bytes;
                assert(desktop.upload_back(m,m,head,ready,t.vram.root,mixed,previous));
                assert(desktop.back_bytes==before_back+4 && desktop.back_seeds==1);
                assert(desktop.back_reused==4*(2175*400-1));
                for(unsigned y=5;y<405;++y)
                    assert(!memcmp(m.back+y*4096+25,under+y*4096+25,2175*4));
                // Same transfer dimensions as the 26,640 KiB event in 11N.
                // The desktop is retained except a 60 KiB background change.
                // A single foreground cursor interrupts the uniform tint.
                rain={800,400,1440,800,17,640,colors};
                rain.tint={2,0,56,2560,1360,67};
                assert(rain.add_cover({0,0,2560,1360,0}));
                changes={};
                for(unsigned y=0;y<1360;++y){
                    auto* line=shadow+4096*y;
                    if(y>=110 && y<170)for(unsigned x=40;x<296;++x)line[x]^=0x1010;
                    damage::under.capture(rain,line,0,2560,y);
                    for(unsigned x=0;x<2560;++x)
                        line[x]=y<56?0xff012300+y:0x241c2024;
                    changes.add(0,2560,y);
                }
                shadow[700*4096+865]=0xffffffff;
                damage::under.publish(rain,{});
                assert(show());
                assert(desktop.pace.frame.upload_pixels==121*2560+60*256);
                assert(desktop.pace.frame.upload_count==5);
                assert(desktop.back_seeds==5 && desktop.repeat_frames==2);
                assert(m.screen[700*4096+865]==0xffffffff);
                for(unsigned y:{56u,110u,169u,399u,400u,700u,799u,800u,1359u})
                    for(unsigned x:{0u,40u,295u,799u,800u,865u,1439u,1440u,2559u})
                        assert(m.screen[y*4096+x]==gr::Desktop::expected_pixel(rain,shadow,x,y));
                for(unsigned y=0;y<1360;++y)
                    assert(!memcmp(shadow+4096*y,previous+4096*y,2560*4));
                printf("12E.2 synthetic crossing: 26640 KiB baseline, %u KiB host transfers, cursor and seams verified\n",
                       desktop.pace.frame.upload_pixels/256);
                assert(!gr::Desktop::packet(1,{5,1,7,1},false,false,false,0,true).count);
                assert(!gr::Desktop::packet(1,{5,1,7,1},true,false,false,1,true).count);
                // Capture the windowed desktop, overwrite it with a uniform
                // grid, then restore a textured desktop with a cursor edit.
                rain={100,100,420,300,17,620,colors};
                const auto windowed=rain;
                changes.full();
                for(unsigned y=0;y<1360;++y)
                    for(unsigned x=0;x<2560;++x)
                        shadow[y*4096+x]=0xff000000|(y*2560+x);
                assert(show());
                changes={};
                for(unsigned k=0;k<12;++k)assert(show());
                assert(desktop.saved_rows==1440 && desktop.cache_captures==1);
                rain={0,0,2560,1360,17,0,colors};
                changes.full();
                for(unsigned y=0;y<1360;++y)
                    for(unsigned x=0;x<2560;++x)shadow[y*4096+x]=colors[x%720];
                assert(show() && desktop.saved_rows==1440);
                rain=windowed;
                for(unsigned y=0;y<1360;++y)memcpy(shadow+y*4096,frozen+y*4096,2560*4);
                shadow[899*4096+1200]^=0x10101;
                const auto baseline=desktop.uploaded;
                assert(show() && desktop.cache_hits==1 && desktop.saved_rows==0);
                assert(desktop.uploaded-baseline==4);
                for(unsigned y=0;y<1440;++y){
                    assert(!memcmp(shadow+4096*y,previous+4096*y,2560*4));
                    assert(!memcmp(shadow+4096*y,m.surface+vram::margin+2560*y,2560*4));
                }
                printf("12E.2 textured restore: one corrected pixel, packed input and CPU mirror verified\n");
                // A partial recapture must yield the backdrop immediately.
                changes={};
                assert(show() && desktop.saved_rows==120);
                rain.tint={2,80,80,440,320,67};
                assert(rain.add_cover({80,80,440,320,0}));
                for(unsigned y=80;y<320;++y) {
                    for(unsigned x=80;x<440;++x)under[4096*y+x]=0xff778899;
                }
                damage::under.publish(rain,windowed);
                assert(show() && !desktop.saved_rows);
                for(unsigned y=80;y<320;++y)
                    for(unsigned x=80;x<440;++x)
                        if(!rain.intersects(x,y,x+1,y+1))
                            assert(m.back[4096*y+x]==0xff778899);
                changes={};
                assert(m.hw.setup(desktop.flips,t));
                desktop.flips.active=true;
                desktop.lock.native=desktop.lock.full=true;
                head.pipeline=true;
                damage::under.publish(rain,rain);
                // Hold each notification through the next shader dispatch.
                // Render Glass, remove it, then move the window between banks.
                for (unsigned i=0;i<8;++i) {
                    head.late=i==5;
                    if (i==3) {rain=windowed; damage::under={};}
                    if (i==4) {
                        rain.left+=320; rain.right+=320;
                        for(unsigned y=100;y<300;++y) {
                            changes.add(100,740,y);
                            for(unsigned x=100;x<420;++x) {
                                shadow[4096*y+x]=0xff123456;
                                shadow[4096*y+x+320]=colors[(x+220)%720];
                            }
                        }
                    }
                    rain.phase+=1;
                    assert(show() && desktop.outstanding()==(i!=0));
                    assert(desktop.native_frames==(i ? i : 1));
                    assert(!desktop.outstanding() || desktop.flips.free_bank()==gr::FlipChannel::none);
                    changes={};
                }
                assert(desktop.overlapped==6 && desktop.partial_flips>=5 && desktop.avoided_pixels);
                assert(desktop.late_pickups==1);
                assert(!desktop.stage_origin(m,m,head,ready,t.vram.root));
                m.hw.blocked=0; // F10 with a flip in flight
                assert(desktop.finish_flip(m,m,head) && !desktop.finish_flip(m,m,head));
                assert(desktop.native_frames==8 && desktop.early_release==8);
                assert(desktop.last_composed && desktop.stage_origin(m,m,head,ready,t.vram.root));
                assert(m.screen[0]==m.output[vram::margin]);
                rain={};
                const auto old_pixel=m.screen[0];
                changes.add(0,1,0);
                shadow[0]=previous[0]^1u;
                assert(show() && desktop.shown==2201 && desktop.native_frames==9);
                assert(head.released==9 && desktop.early_release==9 && desktop.flips.front==0);
                assert(m.banks[0][0]==shadow[0] && m.screen[0]==old_pixel);
                assert(!desktop.last_composed && desktop.flip_timing.frames==9);
                desktop.flips.pending=1;
                assert(!desktop.stage_origin(m,m,head,ready,t.vram.root));
                desktop.flips.pending=gr::FlipChannel::none;
                const auto pad=m.screen[2560];
                assert(desktop.stage_origin(m,m,head,ready,t.vram.root));
                assert(m.screen[0]==shadow[0] && m.screen[2560]==pad);
                for (unsigned y=0;y<1440;++y)
                    assert(!memcmp(m.screen+4096*y,m.banks[0]+4096*y,10240));
                // Exercise the actual CE packets and QMD ring across two
                // unaligned overlapping panes, a floating alpha app and
                // the return to a single grid. Retain captures between flips.
                assert(m.ce_rings==3653);
                const unsigned previous_uploads=desktop.uploads+desktop.repeat_copies;
                head.pipeline=false;
                damage::under.frozen=frozen;
                auto& store=damage::layers;
                store.enabled=true;
                static uint32_t slices[4][128*2560];
                unsigned used=0;
                assert(store.reserve(2,[&]{return slices[used++];}) && used==4);
                rain={30,10,179,101,13,690,colors};
                rain.stack.active=true;rain.stack.count=2;rain.stack.alpha=1;
                rain.stack.panes[0]={2,17,8,145,83,41};
                rain.stack.panes[1]={2,61,19,191,96,42};
                assert(rain.add_cover({17,0,145,83,1}) && rain.add_cover({61,12,191,96,1}) &&
                       rain.add_cover({123,30,201,71,1}) && rain.valid());
                rain.source[0].id=41;
                rain.alpha_rows[0]=75;
                rain.source[1].id=42;
                rain.alpha_rows[1]=77;
                assert(!rain.has_alpha_overlay());
                rain.source[2].id=43;
                rain.alpha_rows[2]=41;
                assert(!rain.has_alpha_overlay(42) && rain.has_alpha_overlay(43));
                assert(rain.alpha_order()==3);
                auto order=rain;
                order.source[2].id=42; order.source[1].id=43;
                assert(order.alpha_order()==2);
                order.source[1].id=41; order.source[0].id=43;
                assert(order.alpha_order()==1);
                changes={};
                for(unsigned y=0;y<108;++y){
                    auto* row=shadow+y*4096;
                    for(unsigned x=0;x<210;++x)
                        row[x]=rain.intersects(x,y,x+1,y+1)?0:0xff000000u+x*381+y*73;
                    for(unsigned i=0;i<2;++i){
                        const auto& p=rain.stack.panes[i];
                        store.capture(rain.stack,i,row,0,210,y);
                        if(y>=p.top && y<p.bottom)
                            for(unsigned x=p.left;x<p.right;++x)row[x]=i?0x50182940:0x40281104;
                    }
                    if(y>=30 && y<71) for(unsigned x=123;x<201;++x)
                        row[x]=0x80100504;
                    changes.add(0,210,y);
                }
                store.publish(rain.stack,{});
                assert(show() && desktop.stack_blurs==1 && desktop.extra_grids==4);
                const auto captured_bytes=desktop.layer_bytes;
                const auto first=m.output[vram::margin+55*2560+83];
                changes={};rain.phase+=223;
                store.publish(rain.stack,rain.stack);
                assert(show() && desktop.layer_bytes==captured_bytes && desktop.stack_intervals==1);
                assert(first!=m.output[vram::margin+55*2560+83]);
                for(unsigned y=0;y<108;y+=3)for(unsigned x=0;x<210;x+=5)
                    assert(m.output[vram::margin+y*2560+x]==gr::Desktop::expected_pixel(rain,shadow,x,y));
                auto old=rain.stack;
                // Shrink onto pure Rainbow. Validate both clamped edges,
                // the palette wrap and the second blur against the CPU.
                rain.stack.panes[0]={2,31,11,145,83,41};
                rain.phase=679;
                store.publish(rain.stack,old);
                assert(store.fuse_bottom(rain) && show() && desktop.fused_frames==1);
                assert(desktop.extra_grids==10 && desktop.layer_bytes==captured_bytes);
                auto verify_panes=[&]{
                    for(unsigned y:{11u,18u,19u,55u,82u,83u}) for(unsigned x=28;x<155;++x)
                        assert(m.output[vram::margin+y*2560+x]==gr::Desktop::expected_pixel(rain,shadow,x,y));
                };
                verify_panes();
                // A single foreground pixel must restore the entire stale
                // capture. Removing it should immediately re-enable fusion.
                m.planes[0][11*2560+31]=0xff112233;
                uint32_t row[100]{};
                row[80]=0xff172345;
                store.capture(rain.stack,0,row,80,81,55);
                store.publish(rain.stack,rain.stack);
                assert(store.bottom_pixels==1 && show() && !desktop.bottom_skipped);
                assert(desktop.trimmed_frames==1 && desktop.filter_saved==2*114*72-9*17-9*9);
                assert(desktop.overlap_grids==desktop.extra_grids && desktop.layer_clocks==4 &&
                       desktop.layer_mhz==4*2500 && desktop.order_timing[2].samples==3);
                assert(desktop.layer_bytes==captured_bytes+114*72*4 && !m.planes[0][11*2560+31]);
                verify_panes();
                row[80]=0;
                store.capture(rain.stack,0,row,80,81,55);
                store.publish(rain.stack,rain.stack);
                assert(store.fuse_bottom(rain) && show() && desktop.fused_frames==2);
                verify_panes();
                assert(desktop.multi_timing.samples==4 && desktop.layer_stage[0].grids==5 &&
                       desktop.layer_stage[1].grids==8 && desktop.layer_stage[2].grids==8);
                old=rain.stack;
                rain.stack.count=0;
                store.publish(rain.stack,old);
                assert(show() && desktop.stack_frames==6 && desktop.extra_grids==16);
                rain.stack={};rain.count=0;
                assert(show() && desktop.stage_origin(m,m,head,ready,t.vram.root));
                // Seven bank copies, three captures, a resumed desktop cache
                // band and one final origin copy, plus the planned uploads.
                assert(desktop.saved_rows==120);
                assert(m.ce_rings==3653+12+desktop.uploads+desktop.repeat_copies-previous_uploads);
                assert(m.ce_rings==desktop.next_ce);
                // No procedural source. Capture a textured XRGB desktop,
                // a premultiplied app and Glass, then change only foreground.
                auto animation=rain;
                rain={};
                rain.stack.active=rain.stack.apps=true;
                rain.stack.count=2;
                rain.stack.panes[0]={1,3,0,89,75,31};
                rain.stack.panes[1]={2,21,3,156,94,32};
                assert(rain.valid() && !rain.colors && rain.stack.blurs()==1);
                changes={};
                for(unsigned y=0;y<100;++y) {
                    auto* row=shadow+y*4096;
                    for(unsigned x=0;x<166;++x) row[x]=0x3456+x*171+y*417;
                    for(unsigned i=0;i<2;++i) {
                        const auto& p=rain.stack.panes[i];
                        store.capture(rain.stack,i,row,0,166,y);
                        if(y>=p.top && y<p.bottom)
                            for(unsigned x=p.left;x<p.right;++x)row[x]=i?0x30201108:0x60280704;
                    }
                    changes.add(0,166,y);
                }
                store.publish(rain.stack,{});
                const auto apps_phase=m.phase;
                // Simulate a session where no Rainbow palette was staged.
                desktop.palette_ready=false;
                m.mem[5][0xf000/4]=0;
                head.pipeline=true;
                assert(show() && desktop.outstanding() && desktop.app_frames==1);
                assert(!desktop.palette_ready && !m.mem[5][0xf000/4]);
                assert(m.phase==apps_phase+4 && m.output[vram::margin]==0xff003456);
                verify_panes();
                changes={};
                store.publish(rain.stack,rain.stack);
                const auto idle_ce=m.ce_rings;
                head.pipeline=false;
                m.hw.blocked=0; // permit confirmation without a successor grid
                assert(show() && desktop.app_idle==1 && m.ce_rings==idle_ce && m.phase==apps_phase+4);
                assert(!desktop.outstanding() && desktop.last_composed);
                for(unsigned x:{0u,3u,33u,155u,160u}) {
                    changes={};changes.add(x,x+1,5);
                    shadow[5*4096+x]=x==160?0x00001122:0x50142207;
                    assert(show() && m.output[vram::margin+5*2560+x]==gr::Desktop::expected_pixel(rain,shadow,x,5));
                }
                // x=0 expands to a warp touching both clients. x=160 is
                // wholly outside and must preserve both rendered panes.
                assert(m.phase==apps_phase+21 && desktop.layer_stage[3].grids==5);
                assert(desktop.retained_passes==3);
                verify_panes();
                changes={};
                const auto before=m.output[vram::margin+55*2560+65];
                row[65]=0xffffffff;
                store.capture(rain.stack,1,row,65,66,55);
                store.publish(rain.stack,rain.stack);
                assert(!store.captures_unchanged(rain.stack,rain.stack) && show());
                assert(m.phase==apps_phase+25 && m.output[vram::margin+55*2560+65]!=before);
                verify_panes();
                assert(desktop.stage_origin(m,m,head,ready,t.vram.root));
                old=rain.stack;
                rain.stack.panes[1].mode=1;
                store.publish(rain.stack,old);
                assert(show() && desktop.app_frames==8 && desktop.app_blur==7 && desktop.app_alpha==8);
                verify_panes();
                store.publish({},rain.stack);
                rain=animation;
                assert(show() && desktop.last_composed && m.ce_rings==desktop.next_ce);
                assert(desktop.palette_ready && m.mem[5][0xf000/4]==colors[0]);
                puts("15A uncached app alpha + blur, idle, XRGB, lower damage, mode change, F10 and Rainbow transition passed");
                // Leave just six columns visible across two opaque covers.
                // Check both banks with retained output, then expose all pixels.
                desktop.copies.readback.enabled=true;
                rain={10,10,330,50,1,710,colors};
                assert(rain.add_cover({10,10,324,30,0}) && rain.add_cover({10,30,324,50,0}));
                auto clipped=gr::Desktop::exposure(rain,rain);
                assert(clipped.clipped && clipped.box.left==324 && clipped.box.right==330);
                auto moved=rain;
                ++moved.covers[1].left;
                assert(!gr::Desktop::exposure(rain,moved).clipped);
                auto transparent=rain;
                transparent.alpha_rows[0]=10;
                assert(!gr::Desktop::exposure(transparent,transparent).clipped);
                const unsigned prior_clips=desktop.clipped_frames;
                for (unsigned i=0;i<4;++i) {
                    changes={};
                    if (i==3) rain.count=0;
                    if (!i || i==3) for(unsigned y=10;y<50;++y) {
                        changes.add(10,330,y);
                        for(unsigned x=10;x<330;++x)
                            shadow[4096*y+x]=(i || x>=324) ? colors[x-10] : 0xff123456;
                    }
                    ++rain.phase;
                    assert(show());
                    const auto* visible=m.banks[desktop.flips.front];
                    for(unsigned y=10;y<50;++y) for(unsigned x=10;x<330;++x)
                        assert(visible[y*4096+x]==(x<324 && i<3 ? 0xff123456u : colors[x-10+rain.phase]));
                }
                assert(desktop.clipped_frames==prior_clips+2 && desktop.copies.readback.pairs);
                puts("15E/15F six-column animation, opaque covers, both banks, uncover and paired verification passed");
                // Reproduce the USB failure at the first app base command.
                // Missing retirement must prevent the blur and display PUT.
                rain={};
                rain.stack.active=rain.stack.apps=true;
                rain.stack.count=1;
                rain.stack.panes[0]={2,3,0,89,75,31};
                store.publish(rain.stack,{});
                m.stall_app=true;
                const auto stopped=m.phase,updates=m.hw.updates;
                assert(!show() && m.timeout_logged && m.sent==1 && m.failed_pass==0);
                assert(m.failed_command==stopped+3 && m.expected_low==m.observed_low+256);
                assert(m.phase==stopped && m.hw.updates==updates && !desktop.outstanding());
                m.stall_app=false;
                rain=animation;
                puts("15A stalled base grid logged the stale signal and withheld presentation");
                damage::layers={};damage::under={};
                puts("15A two Glass passes, clipped alpha, retained input, native flips and return to Rainbow passed");
                assert(desktop.flips.restore(m,m,head));
                puts("12E.2 F10 composed and plain origin staging, pending refusal, visible pixels and padding passed");
                // A stale semaphore must prevent publication of the next FIFO slot.
                m.mem[5][0xd000/4+m.ce_rings%512]=0;
                changes.add(0,1,0);shadow[0]^=1;
                assert(!show() && desktop.shown==2221);
                return true;
            };
            return motion.start(m,m,bar,[]{return true;},t,bell,samples,call,0x600000,pixels,backup,live);
        };
        assert(gr::activate(m.queues,m,t,plan,m,bar,[]{return true;},0x200000,0x400000,pass,animate)==State::answered);
        assert(pass==(n==0));
        if (m.rings==2) {
            assert(m.lanes==(n==7 ? 1u<<14 : n==12 ? 1u<<31 : 0));
            assert(m.guards==(n==8 ? 1u<<15 : n==12 ? 1u<<31 : 0));
            assert(m.edges==(n==12 ? 2u : 0u));
        }
        assert(m.rings==(n>=3 && n<=5 ? 0u : n==6 ? 1u : (!n || n==9 || n>=13) ? 3u : 2u));
        assert(m.disable==(m.rings?1u:0u));
        if (!n || n==18) assert(motion.count==256);
        if (n==18) assert(m.ce_rings==258);
        if (!n) assert(!motion.dirty && !motion.in_blank);
        if (n==18) assert(!motion.in_blank);
        if (n==19 || n==20) assert(!motion.dirty && m.ce_rings==2);
        if (n==21) assert(motion.dirty && !motion.count && m.ce_rings==3);
        if (n==15 || n==16) assert(!motion.dirty);
        if (n==17) assert(motion.dirty && !motion.count);
        if (motion.dirty) assert(gr::paint(m,m,backup,true));
        if (!n) memset(m.screen,0,sizeof(m.screen));
        assert(park(t,true)==(n!=9 && n!=18));
        if (n==23) {
            assert(!pass && t.display_faults==1 && !t.graphics.scheduled &&
                !t.graphics.copy_scheduled && t.client==Client::parked);
            puts("16A.1 display fault stopped work, rejected re-enable, retired CE and GR and parked");
        }
    }
    auto* base=m.surface+vram::margin;
    for (unsigned i=0;i<vram::pixels;++i) base[i]=gr::pixel(i);
    {
        auto sample=[&](bool final){return gr::sample_gradient(m,m,seed.vram.root,final);};
        assert(sample(false) && sample(true));
        for (int index:{-int(vram::margin),-1,0,2559,2560,1440*2560-1,
                        int(vram::pixels),int(vram::pixels+vram::margin-1)}) {
            base[index]^=1;
            assert(!sample(false) && !sample(true));
            base[index]^=1;
        }
        base[1]^=1;
        assert(!sample(false) && sample(true));
        base[1]^=1;
        base[32]^=1;
        assert(sample(false) && !sample(true));
        base[32]^=1;
        m.limit=120;
        assert(!sample(true));
        m.limit=~0u;
        memset(shadow,0,sizeof(shadow));
        auto pack=[&]{return gr::copy_splash(m,m,shadow,backup);};
        assert(pack());
        for (unsigned index:{0u,719*4096+1282u,1439*4096+2559u}) {
            shadow[index]^=1;
            assert(!pack());
            shadow[index]^=1;
        }
        shadow[2560]=1; // Padding never becomes a visible pixel.
        assert(pack() && backup[2560]==0);
        m.limit=100;
        assert(!pack());
        m.limit=~0u;
        puts("17B two gradient passes, all guards, splash rows, spinner, padding and timeouts passed");
    }
    auto check=[&]{return gr::read_frame(m,m,seed.vram.root,pixels);};
    assert(check());
    base[123456]^=1; assert(!check()); base[123456]^=1;
    base[-1]^=1; assert(!check()); base[-1]^=1;
    base[vram::pixels]^=1; assert(!check()); base[vram::pixels]^=1;
    assert(check() && gr::preview(m,m,pixels,backup) && m.preview_checks==1);
    m.limit=400;
    assert(!gr::preview(m,m,pixels,backup) && m.preview_checks==1);
    for (auto word:m.screen) assert(!word);
    struct Raster {
        unsigned y=0,period=0,blank=0;
        void checkpoint(const char*) {}
        void progress(const char* label,unsigned v) {
            if (strstr(label,"measured period")) period=v;
            if (strstr(label,"estimated")) blank=v;
        }
        unsigned cycles_per_ms(){return 1000000;}
        uint64_t cycles(){return 10000ull*y;}
        bool expired(){return false;}
        unsigned operator()(unsigned reg) {
            if (reg==0x68a064) return 1500*65536+2700;
            if (reg==0x68a06c) return 40*65536+100;
            if (reg==0x68a070) return 1480*65536+2660;
            if (reg==0x616330) return y++%1500;
            assert(reg==0x616334);
            return 20;
        }
    } raster;
    gr::Raster candidate{};
    assert(gr::timing(raster,raster,&candidate)==15000 && !candidate.bands());
    assert(raster.period==15000 && raster.blank==600);
    assert(candidate.matches([&](unsigned reg){return raster(reg);}));
    assert(!candidate.matches([&](unsigned reg){return raster(reg)+(reg==0x68a070);}));
    auto malformed=candidate;
    malformed.start+=1;
    assert(!malformed.valid());
    gr::armed=candidate;
    assert(gr::mode(raster) && gr::line(raster)<candidate.lines());
    assert(gr::FlipChannel::wait_us(1400,candidate)==767);
    assert(gr::FlipTiming::device_gap(16666666,16667)==16667);
    assert(gr::FlipTiming::device_gap(33333333,16667)==33333);
    assert(!gr::FlipTiming::device_gap(5000000,16667));
    gr::Pacing slow{};
    slow.fast=true; slow.period_us=16667;
    for (unsigned t:{1u,16668u,33335u,66669u}) slow.record(1,t,t,t,1);
    assert(slow.within_refresh==2 && slow.late_refresh==1 && slow.long_gaps.count==1);
    gr::armed={};
    struct HeadClock {
        unsigned us,lines,row=0;
        bool changed=false,stuck=false;
        uint64_t cycles_per_ms(){return 3000000;}
        uint64_t cycles(){return uint64_t(row)*us*3000/lines;}
        bool expired(){return false;}
        void checkpoint(const char*){}
        void progress(const char*,unsigned){}
        unsigned operator()(unsigned r) {
            if (r==0x68a064) return (lines<<16)|2720;
            if (r==0x68a06c) return ((lines-1449)<<16)|111;
            if (r==0x68a070) return ((lines-9)<<16)|(changed && row ? 2672 : 2671);
            if (r==0x616330) { ++row; return stuck ? 420 : row%lines; }
            assert(r==0x616334);
            return 100;
        }
    };
    for (unsigned us:{5000u,6944u,8333u,10000u,16667u,16683u}) {
        HeadClock clock{us,us==5000?1500u:1481u};
        gr::Raster measured{};
        assert(gr::timing(clock,clock,&measured)==us && measured.period==us);
        assert(measured.bands()==(us==5000));
        gr::armed=measured;
        unsigned y=0;
        assert(gr::blank(clock,clock,y) && y==measured.blank_start());
        clock.changed=true;
        assert(!gr::mode(clock) && !gr::blank(clock,clock,y));
    }
    gr::armed={};
    for (HeadClock clock: {HeadClock{16667,1481,0,true},HeadClock{5000,1500,0,false,true},
                           HeadClock{4167,1500},HeadClock{20000,1500}})
        assert(!gr::timing(clock,clock));
    puts("14A 59.94/60/100/120/144/200 Hz raster discovery, blank, stopped pipe and changed timing passed");
    puts("14A stable raster, layout change, native timestamp validation and 60 Hz missed-frame accounting passed");
    puts("12E.2 pacing, sweep and snapshot retries, fixed status reads, full refresh, resize outlines, edge contact, timer tuning, mixed Glass seams, cached backdrop, back buffer, display routes, phase lock, retained grids, timer waits, frame pacing, P-state, SM timing, alpha, Glass, beam scheduling, split scanout, sparse uploads, Rainbow, GR wraps, overlay preservation, host DMA, desktop ring reuse, damage, stale fence, mock context, queue, private mapping, pixels, guards, preview, shutdown and raster checks passed");
}
