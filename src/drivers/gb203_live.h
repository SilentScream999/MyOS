#pragma once
#include "gb203_channel.h"
#include "gb203_damage.h"

namespace nvidia::live {
struct Discovery { bool graphics,three_d,compute; };
template<class Caps>
static Discovery discover(const Caps& c) {
    Discovery d{};
    if (c.valid!=15 || c.engines>84 || c.classes>100) return d;
    for (unsigned i=0;i<c.engines;++i) d.graphics|=c.engine[i]==1;
    for (unsigned i=0;i<c.classes;++i) {
        d.three_d|=c.oclass[i]==0xce97;
        d.compute|=c.oclass[i]==0xcec0;
    }
    return d;
}
constexpr unsigned stride=vram::display_pitch/4,width=2560,height=1440,band=80;
static_assert(height*vram::display_pitch==vram::console_end);
static_assert(band*width*4<=vram::stage_pages*vram::span);

// Keep the first repaint separate from subsequent desktop changes.
// Only advance the comparison image when both fence and readback agree.
struct Desktop {
    damage::Rows dirty{};
    uint64_t upload_cycles=0,wait_cycles=0,verify_cycles=0;
    unsigned overlaps=0,sampled_rows=0;
    unsigned cursor=0,initial=0,updates=0,frames=0,batches=0,peak_jobs=0;
    uint64_t bytes=0,total_us=0,peak_us=0;
    // Inspect at most one pass around the screen per frame. Yield between
    // rectangles after 8 ms, even with a large repaint still pending.
    template<class IO,class Window,class Sample,class Ready>
    bool present(rm::Trace& t,IO& io,Window& w,Sample sample,Ready ready,
                 const uint32_t* front,uint32_t* previous,const damage::Rows* changes=nullptr) {
        const uint64_t start=io.cycles(),ms=io.cycles_per_ms();
        if (ms<1000 || ms>100000000) return false;
        const unsigned before=t.channel.verified_entries;
        if (changes) dirty.merge(*changes);
        else dirty.full();
        unsigned remaining=height;
        for (unsigned i=0;i<8 && remaining;++i) {
            if (!copy_one(t,io,w,sample,ready,front,previous,remaining)) {
                if (pending) retire(t,io,w,sample,front,previous);
                return false;
            }
            if (io.cycles()-start>=8*ms) break;
        }
        if (!retire(t,io,w,sample,front,previous)) return false;
        ++frames;
        const unsigned jobs=t.channel.verified_entries-before;
        if (jobs>1) ++batches;
        if (jobs>peak_jobs) peak_jobs=jobs;
        const auto elapsed=(io.cycles()-start)/(ms/1000);
        total_us+=elapsed;
        if (elapsed>peak_us) peak_us=elapsed;
        return true;
    }
private:
    channel::Pending fence{};
    unsigned pos0=0,line=0,count=0;
    bool pending=false;
    template<class IO,class Window,class Sample,class Ready>
    bool copy_one(rm::Trace& t,IO& io,Window& w,Sample sample,Ready ready,
                 const uint32_t* front,uint32_t* previous,unsigned& remaining) {
        const auto root=t.vram.root;
        const unsigned step=t.channel.verified_entries+unsigned(pending);
        if (!front || !previous || step<channel::total+2 || step>=channel::limit ||
            !vram::eligible(t) || root!=t.info.region[1].limit+1-3*vram::span || !ready()) return false;
        unsigned left=0,right=width,top=cursor,rows=0;
        if (initial<height) {
            rows=height-top<band ? height-top : band;
            remaining-=rows;
            if (top+rows==height) remaining=0;
        } else {
            left=width;
            right=0;
            for (unsigned i=0;remaining && rows<band;++i) {
                const unsigned y=(cursor+i)%height,base=y*stride;
                --remaining;
                unsigned x=dirty.left[y],end=dirty.right[y];
                dirty.right[y]=0;
                while (x<end && front[base+x]==previous[base+x]) ++x;
                if (x>=end) {
                    // The next search resumes at the end of this band.
                    if (rows) { ++remaining; break; }
                    continue;
                }
                if (!rows) top=y;
                if (x<left) left=x;
                while (end>x && front[base+end-1]==previous[base+end-1]) --end;
                if (end>right) right=end;
                ++rows;
                if (y+1==height) break;
            }
            if (!rows) return true;
            left&=~7u;
            right=(right+7)&~7u;
        }
        const unsigned pitch=right-left,start=top*stride+left;
        constexpr unsigned words=vram::span/4;
        // Prepare the other 1 MiB source while the last copy is in flight.
        const unsigned bank=step&1;
        const auto upload_start=io.cycles();
        auto stage=[&]() {
            for (unsigned i=0;i<rows*pitch;) {
                auto* out=w.page(root-(4+(bank+1)*vram::stage_pages)*vram::span+(i/words)*vram::span);
                if (!out) return false;
                unsigned n=0;
                while (n<words && i<rows*pitch) {
                    const unsigned col=i%pitch;
                    const unsigned count=pitch-col<words-n ? pitch-col : words-n;
                    auto* src=front+start+(i/pitch)*stride+col;
                    for (unsigned j=0;j<count;++j) out[n+j]=src[j];
                    i+=count;
                    n+=count;
                }
                __asm__ volatile("mfence" ::: "memory");
                if (out[n-1]!=front[start+(i-1)/pitch*stride+(i-1)%pitch]) return false;
            }
            return true;
        };
        if constexpr (requires { typename Window::UploadScope; }) {
            typename Window::UploadScope scope;
            if (!stage()) return false;
        } else if (!stage()) return false;
        upload_cycles+=io.cycles()-upload_start;
        if (pending) {
            if (!retire(t,io,w,sample,front,previous)) return false;
            ++overlaps;
        }
        const unsigned signal=0x8c000000+step;
        channel::Packet p{};
        p.emit(channel::method(0x240,3)); p.address(channel::fence); p.emit(signal);
        p.emit(channel::method(0x400,4)); p.address(bank ? vram::upload_b : vram::upload); p.address(vram::screen+4*start);
        p.emit(channel::method(0x410,4)); p.emit(4*pitch); p.emit(vram::display_pitch);
        p.emit(4*pitch); p.emit(rows);
        p.emit(channel::method(0x300,1)); p.emit(0x38e);
        if (!ready() || !channel::execute(t,io,w,sample,step,p,signal,&fence)) return false;
        pending=true;
        pos0=start; line=pitch; count=rows;
        cursor=(top+rows)%height;
        return true;
    }
    template<class IO,class Window,class Sample>
    bool retire(rm::Trace& t,IO& io,Window& w,Sample sample,
                const uint32_t* front,uint32_t* previous) {
        if (!pending) return true;
        pending=false;
        const auto wait=io.cycles();
        if (!channel::complete(t,io,w,sample,fence)) return false;
        const auto verify=io.cycles();
        wait_cycles+=verify-wait;
        constexpr unsigned words=vram::span/4;
        const unsigned start=pos0,rows=count,pitch=line;
        // Every submission needs its fence. Sample a rotating interior row
        // plus both edges, with full row checks on startup and every 64 jobs.
        for (unsigned y=0;y<rows;++y) {
            if (initial==height && fence.step%64 && y && y+1<rows && y!=fence.step%rows) continue;
            ++sampled_rows;
            const unsigned pos=start+y*stride;
            auto* page=w.page((pos/words)*vram::span);
            if (!page) return false;
            auto* dst=page+pos%words;
            unsigned x=0;
            while (x+1<pitch && front[pos+x]==previous[pos+x]) ++x;
            if (dst[0]!=front[pos] || dst[x]!=front[pos+x] ||
                dst[pitch-1]!=front[pos+pitch-1]) return false;
        }
        for (unsigned y=0;y<rows;++y) {
            const unsigned pos=start+y*stride;
            __builtin_memcpy(previous+pos,front+pos,4*pitch);
        }
        verify_cycles+=io.cycles()-verify;
        if (initial<height) initial+=rows;
        else ++updates;
        bytes+=rows*pitch*4;
        ++t.channel.verified_entries;
        return true;
    }
};
}
