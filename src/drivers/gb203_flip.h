#pragma once
#include "gb203_display.h"

namespace nvidia::gr {
// Allocate the CA7D core before CA7E window 0. Retain the active firmware
// bounds and routing. Only window 0 can receive a PUT in this experiment.
struct FlipChannel {
    static constexpr unsigned core_user=0x680000,user=0x690000, original=2, none=3;
    static constexpr unsigned control=0x689000, ring_bytes=4096;
    // The display channel fetches one 4 KiB page of host RAM directly.
    // Use the conservative 40-bit display DMA range even on a 47-bit GPU.
    struct HostPush {
        uint64_t pa=0;
        volatile uint32_t* words=nullptr;
        static constexpr bool address_ok(uint64_t base) {
            return base && !(base&(ring_bytes-1)) && base<=(1ULL<<40)-ring_bytes;
        }
        bool valid() const {
            return address_ok(pa) && words && !(uintptr_t(words)&(ring_bytes-1));
        }
        template<class Resolve> bool mapped(Resolve resolve) const {
            if (!valid()) return false;
            uint64_t actual=0;
            return resolve(uintptr_t(words),&actual) && actual==pa;
        }
        bool clear() const {
            if (!valid()) return false;
            for (unsigned i=0;i<ring_bytes/4;++i) words[i]=0;
            __asm__ volatile("mfence" ::: "memory");
            for (unsigned i=0;i<ring_bytes/4;++i) if (words[i]) return false;
            return true;
        }
        bool intact() const {
            // The last 16 words stay outside all packets and jump slots.
            return valid() && !words[ring_bytes/4-1] && !words[ring_bytes/4-16];
        }
    } ring{},core_ring{};
    // CA7E declares PUT_PTR[13:0]. Bit 31 has no defined pointer meaning.
    // Accept the 12DE raw value only before RM allocates our new channel.
    static constexpr unsigned inherited_put=0x80000000;
    static constexpr unsigned set_inst=0x20800a49,info=0x20800a01,set_pb=0x20800a58;
    static constexpr unsigned display=0xca700000,core=0xca7d0000,window=0xca7e0000;
    static constexpr uint64_t target_root=0x3e4600000ULL;
    // Instance and notifier pages are in VRAM, with an unused page between them.
    static constexpr uint64_t instance=vram::candidate(target_root,0)-4*span;
    static constexpr uint64_t notes=instance+2*span;
    static_assert(instance>=scratch+(1u<<28)+span && notes+2*span==vram::candidate(target_root,0));
    static constexpr uint64_t address(unsigned bank) {
        return bank==original?0:vram::candidate(target_root,bank);
    }
    struct Layout {
        unsigned size,params,pitch,hi,lo,present,notify_hi,notify_lo,notify,locks,windows;
        unsigned storage,point,input,output,composition,alpha,factors;
        bool operator==(const Layout&) const = default;
        // CA7E exposes two selectors per factor (match and no-match).
        bool blend_valid() const {
            if ((composition&~0x10ff0u) || alpha>0xffff) return false;
            // clca7e.h: SRC_COLOR, DST_COLOR, SRC_ALPHA, DST_ALPHA
            constexpr unsigned valid[]={0x167,0x1df,0x10d,0x08b};
            for (unsigned i=0;i<8;++i)
                if (!(valid[i/2]&(1u<<((factors>>(4*i))&15)))) return false;
            return true;
        }
        bool replayable() const {
            return supported() && firmware() && size==0x05a00a00 && params==0xcf &&
                storage<=5 && !point && input==size && output==size && blend_valid();
        }
        bool reset_from(const Layout& before) const {
            return before.replayable() && !size && params==0xe9 && !pitch &&
                !hi && lo==4 && !present && !notify_hi && notify_lo==4 && !notify &&
                !locks && !windows && storage<=5 && !point &&
                (!input || input==before.input) && (!output || output==before.output) &&
                blend_valid();
        }
        bool supported() const {
            const unsigned fmt=params&255;
            return (size==0x05a00a00 || size==0x05a01000) && (fmt==0xe6 || fmt==0xcf) &&
                pitch==256 && hi==0 && lo==5 && present<=1 &&
                !notify_hi && !notify && !(windows&~1u) &&
                ((!notify_lo && !locks) || firmware());
        }
        bool firmware() const {
            // Address zero, PHYSICAL_NVM, ENABLE=0. Only the observed
            // WIN0 + core dependency is understood, never a cursor lock.
            return notify_lo==4 && locks==1 && windows==1 && !present;
        }
        template<class IO> static Layout read(IO& io) {
            auto r=[&](unsigned offset){return io.read(user+offset);};
            return {r(0x224),r(0x22c),r(0x230),r(0x658),r(0x670),r(0x308),
                    r(0x650),r(0x654),r(0x220),r(0x370),r(0x374),
                    r(0x228),r(0x290),r(0x298),r(0x2a4),r(0x2ec),r(0x2f0),r(0x2f4)};
        }
        template<class IO> void report(IO& io) const {
            io.progress("12D WIN0 size:",size);
            io.progress("12D WIN0 params:",params);
            io.progress("12D WIN0 pitch units:",pitch);
            io.progress("15A storage:",storage);
            io.progress("15A point in:",point);
            io.progress("15A size in:",input);
            io.progress("15A size out:",output);
            io.progress("15A composition:",composition);
            io.progress("15A constant alpha:",alpha);
            io.progress("15A blend factors:",factors);
            io.progress("12D ISO high:",hi);
            io.progress("12D ISO low:",lo);
            io.progress("12D present control:",present);
            io.progress("12D notifier high:",notify_hi);
            io.progress("12D notifier low:",notify_lo);
            io.progress("12D notifier control:",notify);
            io.progress("12D interlock:",locks);
            io.progress("12D window interlock:",windows);
        }
    } saved{},allocated{};
    bool needs_image=false,needs_probe=false;
    bool requested=false,owned=false,active=false,dirty=false,failed=false;
    bool core_owned=false;
    unsigned core_put=0;
    unsigned initial_put=0,initial_core=0,window_mask=0,heads_seen=0,channels_seen=0;
    template<class IO> bool core_idle(IO& io) const {
        return io.read(core_user)==(core_owned ? core_put : initial_core) && io.read(core_user+4)==core_put &&
               (!core_owned || core_ring.intact());
    }
    unsigned front=original,pending=none,put=0,sent=0,confirmed=0,wraps=0;
    unsigned last_status=0,late=0,failures=0,polls=0;
    uint64_t posted=0,last_stamp=0;
    // Only live A/B updates can use the firmware's zero minimum interval.
    // BEGIN_MODE always stays NON_TEARING. Startup and recovery use 1.
    bool firmware_interval=false;
    unsigned present_control(unsigned bank,bool detach) const {
        if (detach) return saved.present;
        return active && bank<original && firmware_interval && !saved.present ? 0 : 1;
    }
    // Bound the active poll window in time across refresh rates.
    static constexpr unsigned wait_us(unsigned y,Raster mode={}) {
        const auto lines=mode.lines();
        if (!lines || y>=lines) return 0;
        const unsigned left=(mode.blank_start()+lines-y)%lines;
        const unsigned us=left*mode.period/lines;
        if (us<=54 || us+20>=mode.period) return 0;
        if (y<mode.blank_end()+49 || y>=mode.blank_start()) return 60;
        const unsigned delay=us-33;
        return delay>1000 ? 1000 : delay;
    }
    unsigned free_bank() const {return !needs_probe && pending==none && front<=original ? (front==0?1:0) : none;}
    template<class IO> static bool head_ok(IO& io) {
        return io.read(control)==0 && io.read(control+128)==15 &&
               armed.matches([&](unsigned reg){return io.read(reg);});
    }
    template<class IO> bool idle(IO& io) const {
        return core_owned && core_idle(io) && io.read(user)==put && io.read(user+4)==put;
    }
    template<class IO> bool inherited_idle(IO& io) const {
        return !owned && core_idle(io) && (!initial_put || (initial_put==inherited_put && saved.firmware())) &&
            io.read(user)==initial_put && !io.read(user+4);
    }
    template<class W> static bool clear(W& w,uint64_t base) {
        auto* p=w.page(base);
        if (!p) return false;
        for(unsigned i=0;i<span/4;++i) p[i]=0;
        __asm__ volatile("mfence" ::: "memory");
        return !p[0] && !p[span/4-1];
    }
    // R570 ctrl2080internal.h and gsp_abi_check.c. A rejected request
    // is distinct from a lost reply, which poisons the command queue.
    template<class W,class IO,class Call,class Pin>
    bool acquire(W& w,IO& io,rm::Trace& t,Call call,HostPush host,HostPush core_host,Pin pin) {
        if (!host.valid() || !core_host.valid() || core_host.pa==host.pa ||
            core_host.words==host.words || requested || owned || dirty || !t.vram.scan_pair || t.vram.root!=target_root ||
            !t.vram.verified || !t.graphics.isolated || !vram::eligible(t) ||
            !head_ok(io) || t.requests+2+8+1+2>=rm::slots-1) return false;
        saved=Layout::read(io);
        saved.report(io);
        initial_core=io.read(core_user);
        io.progress("15A CA7D initial PUT:",initial_core);
        io.progress("15A CA7D initial GET:",io.read(core_user+4));
        initial_put=io.read(user);
        io.progress("12D WIN0 PUT before:",initial_put);
        io.progress("12D WIN0 GET before:",io.read(user+4));
        if ((initial_core && initial_core!=inherited_put) || !saved.supported() || !inherited_idle(io) || !(saved==Layout::read(io))) {
            io.checkpoint("12D declined: cannot prove idle firmware window and return address");
            return false;
        }
        // On the observed firmware, RM allocation itself clears WIN0.
        // Decline before asking for ownership if we cannot rebuild it.
        if (initial_put==inherited_put && initial_core==inherited_put &&
            saved.params==0xcf && !saved.replayable()) {
            io.checkpoint("15A unsupported origin geometry or blend, retaining firmware window");
            return false;
        }
        auto empty=[](uint8_t*){};
        if (!call(ctrl(rm::subdevice_id,info,36),empty)) return false;
        const auto* reply=t.graphics.response;
        const auto mask=rm::load(reply+4),heads=rm::load(reply+12),channels=rm::load(reply+32);
        window_mask=mask; heads_seen=heads; channels_seen=channels;
        io.progress("12D RM window mask:",mask);
        io.progress("12D RM heads:",heads);
        io.progress("12D RM channels:",channels);
        if (!(mask&1) || !heads || heads>8 || !channels || channels>128 ||
            !clear(w,instance) || !clear(w,notes) || !host.clear() || !core_host.clear() ||
            !inherited_idle(io) || !head_ok(io) || !(saved==Layout::read(io))) return false;
        io.checkpoint("12D reserving private display instance and window queue");
        requested=true;
        if (!call(ctrl(rm::subdevice_id,set_inst,24),[](uint8_t* a){
                rm::put(a,instance,8); rm::put(a+8,span,8);
                rm::put(a+16,2); rm::put(a+20,2); // FBMEM, write combined
            }) || !call(alloc(rm::device_id,0x730000,0x73,0),empty) ||
            !call(alloc(rm::device_id,display,0xca70,0),empty)) return false;
        // r535_dmac_init / r570_disp_chan_set_pushbuf: a separate coherent
        // queue for each class, instance zero, initial offset zero.
        auto channel=[&](unsigned object,HostPush buffer) {
            const unsigned cls=object>>16;
            if (!inherited_idle(io) || !head_ok(io) || !(saved==Layout::read(io)) ||
                !buffer.intact() || !pin(buffer)) {
                io.checkpoint("15A queue or inherited display changed, address withheld");
                return false;
            }
            io.progress("15A pinned coherent queue for class:",cls);
            if (!call(ctrl(rm::subdevice_id,set_pb,56),[&](uint8_t* a){
                    rm::put(a,1); rm::put(a+8,buffer.pa,8); rm::put(a+16,ring_bytes-1,8);
                    rm::put(a+24,1); rm::put(a+28,cls); a[36]=1;
                    rm::put(a+40,3); rm::put(a+48,1);
                })) return false;
            io.progress("15A requesting DMA channel:",cls);
            return call(alloc(display,object,cls,40),[](uint8_t* a) {
                rm::put(a+32,1); // subDeviceId mask
            });
        };
        core_ring=core_host;
        if (!channel(core,core_ring)) return false;
        core_owned=true;
        io.progress("15A CA7D PUT after RM:",io.read(core_user));
        io.progress("15A CA7D GET after RM:",io.read(core_user+4));
        if (!core_idle(io) || !head_ok(io) || !inherited_idle(io) || !(saved==Layout::read(io))) {
            io.checkpoint("15A CA7D idle or inherited display check failed, skipping CA7E");
            return false;
        }
        io.checkpoint("15A CA7D allocated and idle, retaining firmware bounds");
        ring=host;
        if (!channel(window,ring)) return false;
        owned=true;
        io.progress("15A WIN0 PUT after RM:",io.read(user));
        io.progress("15A WIN0 GET after RM:",io.read(user+4));
        allocated=Layout::read(io);
        needs_image=needs_probe=!(saved==allocated);
        if (needs_image) allocated.report(io);
        if (!idle(io) || !head_ok(io) || !(allocated==Layout::read(io)) ||
            (needs_image && (initial_put!=inherited_put || initial_core!=inherited_put ||
                             !allocated.reset_from(saved)))) {
            io.checkpoint("15A unrecognized window state after allocation, no PUT issued");
            return false;
        }
        if (needs_image) io.checkpoint("15A CA7E reset matched, rebuilding WIN0 at origin");
        else io.checkpoint("12D RM allocated CA7E window 0, inherited layout verified");
        return true;
    }

    // A failed allocation can fall back only before the first display
    // submission. Require a fresh RM round trip, advancing raster and an
    // unchanged firmware window with the last known gradient in memory.
    template<class W,class IO,class Head,class Call,class Safe>
    bool verify_fallback(W& w,IO& io,Head& head,rm::Trace& t,Call call,Safe safe,
                         const uint32_t* desktop=nullptr) const {
        auto unchanged=[&] {
            return !owned && !sent && !dirty && pending==none && !t.graphics.pending &&
                t.requests==t.replies && inherited_idle(io) && head_ok(io) &&
                saved.supported() && saved==Layout::read(io) && safe();
        };
        io.progress("15A fallback pending RPC:",t.graphics.pending);
        io.progress("15A fallback core PUT:",io.read(core_user));
        io.progress("15A fallback core GET:",io.read(core_user+4));
        io.progress("15A fallback WIN0 PUT:",io.read(user));
        io.progress("15A fallback WIN0 GET:",io.read(user+4));
        if (!requested || !unchanged() ||
            !call(ctrl(rm::subdevice_id,info,36),[](uint8_t*){})) return false;
        const auto* reply=t.graphics.response;
        if (rm::load(reply+4)!=window_mask || rm::load(reply+12)!=heads_seen ||
            rm::load(reply+32)!=channels_seen || !unchanged()) return false;
        if (!check_origin(w,io,head,unchanged,desktop)) return false;
        io.checkpoint("15A verified original display, two blanks and RM liveness before fallback");
        return true;
    }

    template<class W,class IO,class Head,class Check>
    static bool check_origin(W& w,IO& io,Head& head,Check unchanged,const uint32_t* desktop) {
        unsigned scan=0;
        for (unsigned pass=0;pass<2;++pass) {
            if (!blank(head,io,scan) || !unchanged()) return false;
            for (unsigned i=0;i<9;++i) {
                const auto x=i*(frame_width-1)/8,y=i*(frame_height-1)/8;
                auto* data=w.page((y/4)*span);
                const auto expected=desktop ? desktop[y*frame_stride+x] : pixel(y*frame_width+x,vram::frames);
                if (!data || data[(y%4)*frame_stride+x]!=expected)
                    return false;
            }
        }
        return unchanged();
    }

    Layout at_origin(unsigned slot) const {
        auto expected=saved;
        const auto record=notes+4*slot;
        expected.notify_hi=unsigned(record>>32);
        expected.notify_lo=unsigned(record)|5u;
        expected.present=1;
        expected.locks=0;
        expected.windows=1;
        return expected;
    }
    template<class W,class IO,class Head,class Safe>
    bool verify_origin(W& w,IO& io,Head& head,Safe safe,const uint32_t* desktop=nullptr) {
        auto unchanged=[&] {
            return owned && dirty && !failed && !needs_image && sent==1 && confirmed==1 &&
                pending==none && front==original && idle(io) && head_ok(io) &&
                at_origin(0)==Layout::read(io) && safe();
        };
        if (!unchanged() || !check_origin(w,io,head,unchanged,desktop)) {
            io.checkpoint("15A original window or pixel verification failed");
            return false;
        }
        needs_probe=false;
        io.checkpoint("15A origin verified through two blanks and pixel samples");
        return true;
    }

    // One pending update. A completion record is unique until retirement.
    // The display DMA engine uses byte offsets and a JUMP to byte zero.
    template<class W,class IO>
    bool post(W& w,IO& io,unsigned bank,bool detach=false) {
        if (!owned || !ring.intact() || pending!=none || bank>original || (bank<original && bank==front) ||
            (detach && (bank!=original || front!=original)) || (failed && bank!=original) ||
            !idle(io) || !head_ok(io) || (put&3) || put>=ring_bytes) return false;
        // A reset window can only receive the original image. Do not
        // retry an uncertain initialization over partially changed state.
        if (needs_probe && bank!=original) return false;
        if (needs_image && (detach || !(allocated==Layout::read(io)))) return false;
        if (!dirty && !needs_image && !(saved==Layout::read(io))) return false;
        if (bank!=original) {
            if (sent==1 && front==original && !(at_origin(0)==Layout::read(io))) return false;
            const auto expected=address(front);
            if (io.read(user+0x658)!=unsigned(expected>>32) ||
                io.read(user+0x670)!=(unsigned(expected)|5u)) return false;
        }
        const uint64_t base=address(bank);
        const unsigned slot=(sent%64)*16;
        const auto record=notes+4*slot;
        auto* n=w.page(notes);
        if (!n) return false;
        n[slot]=0; n[slot+1]=0; n[slot+2]=1; n[slot+3]=0; n[slot+4]=guard;
        __asm__ volatile("mfence" ::: "memory");
        if (n[slot] || n[slot+2]!=1 || n[slot+4]!=guard) return false;
        // Leave the PRAMIN window on the notification page. The CPU
        // publishes commands from coherent system RAM, never via BAR1.
        auto* p=ring.words;
        // Leave a JUMP slot and prefetch margin, including on recovery.
        // Restore the saved core flag in assembly only, after UPDATE.
        // Submitting it with UPDATE would wait for an unowned core channel.
        constexpr unsigned init_words=18+2*10;
        const unsigned words=needs_image ? init_words : (detach && saved.locks ? 20 : 18);
        unsigned at=put/4;
        if (at+words+16>=ring_bytes/4) {
            p[at]=0x20000000;
            __asm__ volatile("mfence" ::: "memory");
            if (p[at]!=0x20000000) return false;
            at=0;
            ++wraps;
        }
        unsigned cmd[init_words]{},len=0;
        auto method=[&](unsigned offset,unsigned data){
            cmd[len++]=(1u<<18)|offset;
            cmd[len++]=data;
        };
        method(0x650,detach?saved.notify_hi:unsigned(record>>32));
        method(0x654,detach?saved.notify_lo:(unsigned(record)|5u));
        method(0x220,saved.notify);
        method(0x658,unsigned(base>>32));
        method(0x670,unsigned(base)|5u);
        method(0x308,present_control(bank,detach));
        if (needs_image) {
            // Nouveau wndwca7e_image_set and wndwc37e_blend_set. Commit
            // the saved geometry and blend state in the same UPDATE.
            method(0x224,saved.size);
            method(0x228,saved.storage);
            method(0x22c,saved.params);
            method(0x230,saved.pitch);
            method(0x290,saved.point);
            method(0x298,saved.input);
            method(0x2a4,saved.output);
            method(0x2ec,saved.composition);
            method(0x2f0,saved.alpha);
            method(0x2f4,saved.factors);
        }
        method(0x370,0);
        method(0x374,detach?saved.windows:1);
        method(0x200,1); // release ELV, no core/IMMEDIATE interlock
        if (detach && saved.locks) method(0x370,saved.locks);
        if (len!=words) return false;
        for(unsigned i=0;i<len;++i) p[at+i]=cmd[i];
        __asm__ volatile("mfence" ::: "memory");
        for(unsigned i=0;i<len;++i) if (p[at+i]!=cmd[i]) return false;
        if (!ring.intact() || !idle(io) || !head_ok(io)) return false;
        if (needs_image && !(allocated==Layout::read(io))) return false;
        dirty=true;
        posted=io.cycles();
        put=(at+len)*4;
        pending=bank;
        ++sent;
        io.display_put(put);
        const auto actual=io.read(user);
        if (sent<=5 || actual!=put) {
            io.progress("15A submitted bank:",bank);
            io.progress("15A expected PUT:",put);
            io.progress("15A raw PUT:",actual);
        }
        return actual==put;
    }

    template<class W,class IO,class Head>
    bool retire(W& w,IO& io,Head& head,bool live,bool* deferred=nullptr) {
        if (deferred) *deferred=false;
        if (pending==none || !sent || !dirty) return false;
        const auto rate=io.cycles_per_ms();
        if (rate<1000 || rate>100000000) return false;
        const unsigned slot=((sent-1)%64)*16;
        // GET alone only proves command fetch. Wait for a new NVDISPLAY
        // BEGUN/FINISHED timestamp and non-tearing status on this record.
        const auto timeout=armed.period>10000 ? rate*armed.period*3/1000 : rate*30;
        for (unsigned k=0;k<150000 && io.cycles()-posted<timeout;++k) {
            auto* n=w.page(notes);
            if (!n || n[slot+4]!=guard) break;
            ++polls;
            const unsigned status=n[slot];
            last_status=status;
            const unsigned state=status>>30;
            if (state==3 || (status&0x200)) break;
            if (state==1 || state==2) {
                const unsigned lo=n[slot+2],hi=n[slot+3];
                const uint64_t stamp=(uint64_t(hi)<<32)|lo;
                if (lo!=1 && stamp>last_stamp && idle(io)) {
                    const auto addr=address(pending);
                    if (io.read(user+0x658)!=unsigned(addr>>32) ||
                        io.read(user+0x670)!=(unsigned(addr)|5u) || !head_ok(io) ||
                        (live && io.read(user+0x308)!=present_control(pending,false))) break;
                    if (pending==original && !(at_origin(slot)==Layout::read(io))) {
                        io.checkpoint("15A original window readback mismatch");
                        Layout::read(io).report(io);
                        break;
                    }
                    needs_image=false;
                    if (io.cycles()-posted>=rate*(armed.period+2000)/1000) ++late;
                    last_stamp=stamp;
                    front=pending;
                    pending=none;
                    ++confirmed;
                    if (sent<=5) io.progress("15A confirmed bank:",front);
                    return true;
                }
            }
            if (live) {
                // A late PUT can miss the expected blank. If a new frame
                // appeared during that wait, allow its private render.
                // Neither bank is released. Only one deferral is allowed
                // and the original 30 ms notification deadline still applies.
                if constexpr (requires {head.queued_successor();}) {
                    if (deferred && !state && pending<original && head.queued_successor()) {
                        *deferred=true;
                        return false;
                    }
                }
                const auto y=line(head);
                if (y==UINT32_MAX) break;
                // Avoid a tight PRAMIN/raster read loop across blank. A short
                // nap is interruptible and still uses the original deadline.
                const auto until_blank=wait_us(y,armed);
                const auto delay=until_blank ? until_blank : (k>=3 ? 18u : 0u);
                if (delay && head.rest(delay)) continue;
            }
            __asm__ volatile("pause");
        }
        ++failures;
        failed=true;
        io.progress("12D incomplete notifier status:",last_status);
        io.progress("12D expected PUT:",put);
        io.progress("12D observed GET:",io.read(user+4));
        if (needs_image) Layout::read(io).report(io);
        return false;
    }
    template<class W,class IO,class Head>
    bool restore(W& w,IO& io,Head& head) {
        active=false;
        if (!dirty) return !needs_image && owned && idle(io) && head_ok(io) && saved==Layout::read(io);
        if (pending!=none) {
            // Never overwrite an unfetched packet. A consumed packet with
            // an uncertain result may only be followed by an origin update.
            const auto start=io.cycles();
            for(unsigned k=0;k<50000 && !idle(io) && io.cycles()-start<io.cycles_per_ms()*10;++k)
                __asm__ volatile("pause");
            if (!idle(io)) return false;
            pending=none;
        }
        if (!post(w,io,original) || !retire(w,io,head,false) ||
            !post(w,io,original,true)) return false;
        // The final update disables notification and restores present
        // control. Require GET and two raster wraps before releasing it.
        const auto start=io.cycles();
        unsigned prev=UINT32_MAX,wrap=0;
        for(unsigned k=0;k<200000 && io.cycles()-start<io.cycles_per_ms()*25;++k) {
            if (!idle(io)) continue;
            const auto y=line(head);
            if (y==UINT32_MAX) return false;
            if (y<prev && prev!=UINT32_MAX) ++wrap;
            prev=y;
            if (wrap==2) {
                if (!head_ok(io) || !(Layout::read(io)==saved)) {
                    io.checkpoint("15A window restore readback mismatch");
                    Layout::read(io).report(io);
                    return false;
                }
                pending=none;
                dirty=false;
                io.checkpoint("12D origin confirmed, notifier detached, original layout restored");
                return true;
            }
        }
        return false;
    }
};
}
