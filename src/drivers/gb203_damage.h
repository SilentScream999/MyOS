#pragma once
#include <stdint.h>
namespace nvidia::damage {
constexpr unsigned height=1440,width=2560,stride=4096;
// Row bounds are half open. A zero end means clean.
struct Rows {
    uint16_t left[height]{},right[height]{};
    void add(unsigned l,unsigned r,unsigned y) {
        if (r>width) r=width;
        if (l>=r || y>=height) return;
        if (!right[y] || left[y]>l) left[y]=l;
        if (right[y]<r) right[y]=r;
    }
    bool any() const {
        for (auto end:right) if (end) return true;
        return false;
    }
    void full() {
        for (unsigned y=0;y<height;++y) add(0,width,y);
    }
    void merge(const Rows& other) {
        for (unsigned y=0;y<height;++y)
            if (other.right[y]) add(other.left[y],other.right[y],y);
    }
    uint64_t publish(Rows& out,uint32_t* dest,const uint32_t* src) {
        uint64_t bytes=0;
        for (unsigned y=0;y<height;++y) {
            out.left[y]=left[y];
            out.right[y]=right[y];
            if (!right[y]) continue;
            const auto pos=y*stride+left[y],size=4u*(right[y]-left[y]);
            __builtin_memcpy(dest+pos,src+pos,size);
            bytes+=size;
            right[y]=0;
        }
        return bytes;
    }
};
static Rows collected,queued;
// Full initialization remains mandatory. Amortize later checks for writes
// outside the window manager. Advance only on a writable snapshot.
struct Sweep {
    static constexpr unsigned chunks=120,lines=height/chunks;
    static_assert(lines*chunks==height);
    unsigned row=0;
    // An untracked writer can still change the console. Check the same
    // 12 rows on silent ticks, without freezing or handing off a clean frame.
    bool changed(const uint32_t* a,const uint32_t* b) const {
        for(unsigned y=row;y<row+lines;++y)
            for(unsigned x=0;x<width;++x)
                if (a[y*stride+x]!=b[y*stride+x]) return true;
        return false;
    }
    void advance() { row=(row+lines)%height; }
    void add(Rows& rows) {
        for (unsigned i=0;i<lines;++i) rows.add(0,width,row+i);
        advance();
    }
};
static Sweep sweep;
// The previous lower band sometimes retires just after the compositor
// checks the mailbox. Yield the gate briefly without touching its pixels.
struct Retry {
    unsigned tried=0,recovered=0;
    template<class Busy,class Clock,class Sleep>
    void run(uint64_t start,uint64_t per_us,Busy busy,Clock now,Sleep sleep) {
        if (!start || !per_us || !busy()) return;
        const uint64_t initial=now();
        if (initial<start || (initial-start)/per_us>=600) return;
        ++tried;
        for (unsigned i=0;i<12 && busy();++i) {
            const auto t=now();
            if (t<initial || (t-start)/per_us>=900 || (t-initial)/per_us>=720) break;
            if (!sleep(60)) break;
        }
    }
};
static Retry retry;
// Counts validated scanout copies, independent of software redraws.
static unsigned completed,coalesced;
struct Cover {
    int left,top,right,bottom;
    unsigned shadow;
    bool operator==(const Cover&) const = default;
    bool valid() const {
        return left>=-8192 && top>=-8192 && left<right && top<bottom &&
               right<=8192 && bottom<=8192 && shadow<=1;
    }
};
static_assert(sizeof(Cover)==20);
struct Tint {
    unsigned mode=0,left=0,top=0,right=0,bottom=0;
    int id=0;
    bool operator==(const Tint&) const = default;
    bool contains(unsigned x,unsigned y) const {
        return mode && x>=left && x<right && y>=top && y<bottom;
    }
};
// In a layered scene each blur splits the retained foreground. Ordinary
// transparent windows can be folded in either above or below any split.
struct Stack {
    static constexpr unsigned limit=8;
    // Keep the seven-client app limit while testing without slot 7.
    // The independent Rainbow path still allows eight captures.
    bool active=false,apps=false;
    unsigned count=0,alpha=0;
    Tint panes[limit]{};
    unsigned blurs() const {
        unsigned n=0;
        for (unsigned i=0;i<count && i<limit;++i) n+=panes[i].mode==2;
        return n;
    }
    int find(int id) const {
        for (unsigned i=0;i<count;++i) if (panes[i].id==id) return i;
        return -1;
    }
    bool valid() const {
        if (!active) return !count && !alpha && !apps;
        if (apps && (!count || count>=limit || alpha)) return false;
        if (count>limit || alpha>limit-count || !(count+alpha)) return false;
        for (unsigned i=0;i<count;++i) {
            const auto& p=panes[i];
            if ((p.mode!=2 && !(apps && p.mode==1)) || p.left>=p.right || p.top>=p.bottom || p.right>width ||
                p.bottom>height || find(p.id)!=int(i)) return false;
        }
        return true;
    }
    bool operator==(const Stack&) const = default;
};
struct Rainbow {
    unsigned left=0,top=0,right=0,bottom=0,phase=0,bias=0;
    const uint32_t* colors=nullptr;
    static constexpr unsigned limit=8;
    unsigned count=0;
    Cover covers[limit]{};
    Tint tint{};
    // Host-only metadata. The GPU still receives exactly five words per cover.
    struct Source { unsigned id=0,pid=0; uint64_t revision=0; };
    Source source[limit]{};
    // A normal premultiplied client entirely inside the moving pane can
    // be blended into its foreground on damage. Keep the original cover
    // for shadow geometry, but seal only the title bar of that window.
    unsigned alpha_rows[limit]{};
    Stack stack{};
    // Covers are recorded back to front. Classify only plain alpha
    // clients, including cover zero. A mixture gets its own bucket.
    unsigned alpha_order() const {
        if (!stack.active || !stack.alpha || stack.count<2 || count>limit) return 0;
        unsigned seen=0,mask=0;
        for (unsigned i=0;i<count;++i) {
            if (!alpha_rows[i]) continue;
            if (stack.find(source[i].id)>=0) ++seen;
            else mask|=!seen ? 1u : seen<stack.count ? 2u : 4u;
        }
        if (seen!=stack.count || !mask) return 0;
        return mask==1 ? 1 : mask==2 ? 2 : mask==4 ? 3 : 4;
    }
    bool has_alpha_overlay(unsigned id=0) const {
        for (unsigned i=1;i<count && i<limit;++i)
            if (alpha_rows[i] && (!id || source[i].id==id) &&
                (!stack.active || stack.find(source[i].id)<0)) return true;
        return false;
    }
    bool menu=false;
    unsigned popup=0; // taskbar modes 1..5, clipboard 6
    bool add_cover(Cover c) {
        if (count>=limit || !c.valid()) return false;
        covers[count++]=c;
        return true;
    }
    bool add_alpha_overlay(Cover c,int client_top,bool blur) {
        if (!count || !tint.mode || blur || !c.valid() ||
            client_top<c.top || client_top>=c.bottom) return false;
        // Only the visible portion is sampled. Outside the pane the
        // shader treats cover bodies as opaque, so retain the fallback.
        const int l=c.left<0?0:c.left, t=client_top<0?0:client_top;
        const int r=c.right>int(width)?int(width):c.right;
        const int b=c.bottom>int(height)?int(height):c.bottom;
        if (l>=r || t>=b || l<int(tint.left) || r>int(tint.right) ||
            t<int(tint.top) || b>int(tint.bottom) || !add_cover(c)) return false;
        alpha_rows[count-1]=c.bottom-client_top;
        return true;
    }
    bool add_panel(Cover c,unsigned kind) {
        if (kind>6 || c.shadow || !add_cover(c)) return false;
        if (kind) popup=kind;
        else menu=true;
        return true;
    }
    bool over_tint(int l,int t,int r,int b) const {
        return tint.mode && l<r && t<b && l<int(tint.right) && r>int(tint.left) &&
               t<int(tint.bottom) && b>int(tint.top);
    }
    // In the single-grid path cover zero owns the premultiplied pane.
    // Seal XRGB repairs and title bars, leaving alpha client rows intact.
    void seal_opaque(uint8_t* pixels,unsigned pitch,int l,int t,int r,int b) const {
        if (count<2 || count>limit || !over_tint(l,t,r,b)) return;
        if (l<int(tint.left)) l=tint.left;
        if (t<int(tint.top)) t=tint.top;
        if (r>int(tint.right)) r=tint.right;
        if (b>int(tint.bottom)) b=tint.bottom;
        for (unsigned i=1;i<count;++i) {
            const auto& c=covers[i];
            const int x0=c.left>l?c.left:l, x1=c.right<r?c.right:r;
            if (x0>=x1) continue;
            const int end=c.bottom-int(alpha_rows[i]);
            for (int y=c.top>t?c.top:t;y<b && y<end;++y) {
                auto* row=(uint32_t*)(pixels+uint64_t(y)*pitch);
                for (int x=x0;x<x1;++x) row[x]|=0xff000000u;
            }
        }
    }
    bool resizing=false,edge_only=false;
    // Resize outlines live in the cursor overlay until mouse release.
    // The committed native surface remains usable throughout the drag.
    static bool native(bool system,int w,int h,int canvas_w,int canvas_h) {
        return system && w>0 && h>0 && w==canvas_w && h==canvas_h;
    }
    bool intersects(int x1,int y1,int x2,int y2) const {
        return x1<x2 && y1<y2 && x1<int(right) && y1<int(bottom) &&
               x2>int(left) && y2>int(top);
    }
    bool crossing() const {
        return tint.mode && (tint.left<left || tint.right>right || tint.top<top || tint.bottom>bottom);
    }
    bool valid() const {
        if (count>limit || !stack.valid()) return false;
        if (stack.apps) return !left && !right && !top && !bottom && !phase && !bias &&
            !colors && !count && !tint.mode && !menu && !popup;
        if (stack.active && (tint.mode || stack.alpha+stack.count>count)) return false;
        if (tint.mode && (tint.mode>2 || tint.right>width || tint.bottom>height ||
            tint.left>=right || tint.right<=left || tint.top>=bottom || tint.bottom<=top ||
            tint.left>=tint.right ||
            tint.top>=tint.bottom || !count)) return false;
        for (unsigned i=0;i<count;++i) if (!covers[i].valid()) return false;
        return colors && left<right && right<=width && top<bottom && bottom<=height &&
               phase<720 && bias<720;
    }
    bool same_cover(unsigned i,const Rainbow& b) const {
        return i<count && i<b.count && covers[i]==b.covers[i] && alpha_rows[i]==b.alpha_rows[i];
    }
    bool same_covers(const Rainbow& b) const {
        if (count>limit || count!=b.count) return false;
        for (unsigned i=0;i<count;++i) if (!same_cover(i,b)) return false;
        return true;
    }
    bool same_area(const Rainbow& b) const {
        return same_client(b) && same_covers(b);
    }
    bool same_backing(const Rainbow& b) const {
        return left==b.left && top==b.top && right==b.right && bottom==b.bottom &&
               bias==b.bias && colors==b.colors;
    }
    bool same_client(const Rainbow& b) const {
        return same_backing(b) && tint==b.tint && stack==b.stack;
    }
    // Only a current, fully covering opaque panel can replace scene work.
    // A crossing pane still needs fresh hidden blur samples for its halo.
    bool panel_only(unsigned kind,bool start,Cover panel,int l,int t,int r,int b) const {
        return !stack.active && (kind || start) && !(kind && start) && popup==kind && menu==start &&
               count && valid() && !crossing() && covers[count-1]==panel &&
               panel.left<=l && panel.top<=t && panel.right>=r && panel.bottom>=b;
    }
};
// Scratch belongs to the single compositor. Begin a new mapping for
// each clipped pane. Keep the reused row separate from resize grips.
struct ScaledRow {
    unsigned indices[width]{};
    uint32_t values[width]{};
    const uint32_t* source=nullptr;
    unsigned length=0;
    bool map(unsigned offset,unsigned count,unsigned src_width,unsigned dst_width) {
        source=nullptr;length=0;
        if(!src_width || !count || count>width || offset>=dst_width || count>dst_width-offset)return false;
        for(unsigned x=0;x<count;++x)
            indices[x]=(2ull*(offset+x)+1)*src_width/(2ull*dst_width);
        length=count;
        return true;
    }
    void copy(uint32_t* dst,const uint32_t* row) {
        if (row!=source) {
            for(unsigned i=0;i<length;++i)values[i]=row[indices[i]];
            source=row;
        }
        __builtin_memcpy(dst,values,length*4);
    }
};
// Capture the scene just before the premultiplied pane overwrites it.
// The compositor may build later frames while the presenter owns frozen.
struct Underlay {
    uint32_t *pixels=nullptr,*frozen=nullptr;
    Rows pending{};
    // The grid needs the union for its redraw bounds. DMA must keep
    // the four sides separate so it never copies the procedural interior.
    Tint queued{},sides[4]{};
    static void include(Tint& a,unsigned l,unsigned r,unsigned y) {
        if (!a.mode) a={1,l,y,r,y+1};
        if (l<a.left) a.left=l;
        if (r>a.right) a.right=r;
        a.bottom=y+1;
    }
    template<class Visit>
    static void spans(const Rainbow& a,unsigned l,unsigned r,unsigned y,Visit visit) {
        if (l<a.tint.left) l=a.tint.left;
        if (r>a.tint.right) r=a.tint.right;
        if (l>=r || y<a.tint.top || y>=a.tint.bottom) return;
        if (y<a.top || y>=a.bottom) {
            visit(y<a.top?0:1,l,r);
        } else {
            if (l<a.left) visit(2,l,r<a.left?r:a.left);
            if (r>a.right) visit(3,l>a.right?l:a.right,r);
        }
    }
    void capture(const Rainbow& a,const uint32_t* line,unsigned x,unsigned end,unsigned y) {
        if (!a.crossing() || !pixels || y>=height || end>width) return;
        spans(a,x,end,y,[&](unsigned,unsigned l,unsigned r){
            __builtin_memcpy(pixels+y*stride+l,line+l,(r-l)*4);
            pending.add(l,r,y);
        });
    }
    static bool same_footprint(const Rainbow& a,const Rainbow& b) {
        return a.crossing() && b.crossing() &&
            a.left==b.left && a.right==b.right && a.top==b.top && a.bottom==b.bottom &&
            a.tint.left==b.tint.left && a.tint.right==b.tint.right &&
            a.tint.top==b.tint.top && a.tint.bottom==b.tint.bottom;
    }
    void publish(const Rainbow& a,const Rainbow& last) {
        queued={};
        for(auto& side:sides)side={};
        if (a.crossing() && a.valid() && frozen && pixels) {
            const auto& t=a.tint;
            const bool force=!same_footprint(a,last);
            for (unsigned y=t.top;y<t.bottom;++y) {
                if (!force && !pending.right[y]) continue;
                spans(a,force?t.left:pending.left[y],force?t.right:pending.right[y],y,
                      [&](unsigned side,unsigned l,unsigned r){
                    const auto i=y*stride;
                    if (!force) {
                        while (l<r && frozen[i+l]==pixels[i+l]) ++l;
                        while (l<r && frozen[i+r-1]==pixels[i+r-1]) --r;
                    }
                    if (l==r) return;
                    __builtin_memcpy(frozen+i+l,pixels+i+l,(r-l)*4);
                    include(sides[side],l,r,y);
                    include(queued,l,r,y);
                });
            }
        }
        pending={};
    }
};
static Underlay under;
// CPU-only pages. During composition live can advance while frozen belongs
// to the presenter. The existing coherent host_back is the sole DMA source.
struct LayerStore {
    struct Plane {
        uint32_t *live=nullptr,*frozen=nullptr;
        Tint pending{},queued{};
    } planes[Stack::limit]{};
    bool enabled=false,retired=false;
    // Count nonempty pixels in the published bottom capture. A single
    // shadow, grip or transparent foreground disqualifies the table lookup.
    unsigned bottom_pixels=0;
    Rows occupied{};
    Tint foreground{};
    struct Filter {
        Tint horizontal{},vertical{};
        unsigned saved=0;
    };
    // Only taps touching nonzero foreground differ from pure Rainbow.
    // V needs four additional scratch rows above and below its output.
    Filter filter(const Rainbow& rain) const {
        if (!bottom_pixels || !foreground.mode || rain.stack.apps || !rain.stack.count) return {};
        const auto& p=rain.stack.panes[0];
        if (p.left<rain.left || p.top<rain.top || p.right>rain.right || p.bottom>rain.bottom) return {};
        auto v=foreground;
        if (v.left<p.left || v.right>p.right || v.top<p.top || v.bottom>p.bottom) return {};
        v.left=v.left>p.left+4?v.left-4:p.left;
        v.top=v.top>p.top+4?v.top-4:p.top;
        v.right=v.right+4<p.right?v.right+4:p.right;
        v.bottom=v.bottom+4<p.bottom?v.bottom+4:p.bottom;
        auto h=v;
        h.top=h.top>p.top+4?h.top-4:p.top;
        h.bottom=h.bottom+4<p.bottom?h.bottom+4:p.bottom;
        auto area=[](Tint t) {return (t.right-t.left)*(t.bottom-t.top);};
        const auto saved=2*area(p)-area(h)-area(v);
        return saved>area(p)/4 ? Filter{h,v,saved} : Filter{};
    }
    bool fuse_bottom(const Rainbow& rain) const {
        if (rain.stack.apps || !rain.stack.count || bottom_pixels) return false;
        const auto& p=rain.stack.panes[0];
        return p.left>=rain.left && p.top>=rain.top && p.right<=rain.right && p.bottom<=rain.bottom;
    }
    static constexpr unsigned pages=width*height*4/4096;
    static_assert(pages*4096==width*height*4);
    template<class Free> void release(Free free_page_run) {
        for (auto& p:planes) {
            if (p.live) free_page_run(p.live);
            if (p.frozen) free_page_run(p.frozen);
            p={};
        }
        bottom_pixels=0;
        foreground={};
        occupied={};
        enabled=false;
    }
    template<class Alloc> bool reserve(unsigned n,Alloc alloc) {
        if (!enabled || n>Stack::limit) return false;
        for (unsigned i=0;i<n;++i) {
            auto& p=planes[i];
            if (!p.live) p.live=alloc();
            if (!p.frozen) p.frozen=alloc();
            if (!p.live || !p.frozen) return false;
        }
        return true;
    }
    void capture(const Stack& stack,unsigned i,const uint32_t* row,unsigned l,unsigned r,unsigned y) {
        const auto& rect=stack.panes[i];
        if (l<rect.left) l=rect.left;
        if (r>rect.right) r=rect.right;
        if (l>=r || y<rect.top || y>=rect.bottom) return;
        auto& p=planes[i];
        __builtin_memcpy(p.live+y*width+l,row+l,(r-l)*4);
        auto& box=p.pending;
        if (!box.mode) box={1,l,y,r,y+1};
        if (l<box.left) box.left=l;
        if (r>box.right) box.right=r;
        if (y<box.top) box.top=y;
        if (y>=box.bottom) box.bottom=y+1;
    }
    bool captures_unchanged(const Stack& s,const Stack& old) const {
        if (!enabled || !s.apps || !s.valid() || s!=old) return false;
        for (unsigned i=0;i<s.count;++i)
            if (!planes[i].frozen || planes[i].queued.mode) return false;
        return true;
    }
    void publish(const Stack& s,const Stack& old) {
        if (!s.valid()) return;
        if (!s.count || !old.count || s.apps!=old.apps || s.panes[0]!=old.panes[0]) {
            bottom_pixels=0;
            foreground={};
        }
        for (unsigned i=0;i<Stack::limit;++i) {
            auto& p=planes[i];
            const auto box=p.pending;
            p.pending=p.queued={};
            if (i>=s.count) continue;
            const auto& rect=s.panes[i];
            const bool force=s.apps!=old.apps || i>=old.count || rect!=old.panes[i];
            if (!force && !box.mode) continue;
            for (unsigned y=rect.top;y<rect.bottom;++y) {
                if (!force && (y<box.top || y>=box.bottom)) continue;
                unsigned l=rect.left,r=rect.right;
                const auto base=y*width;
                if (!force) {
                    if (l<box.left) l=box.left;
                    if (r>box.right) r=box.right;
                    while (l<r && p.live[base+l]==p.frozen[base+l]) ++l;
                    while (l<r && p.live[base+r-1]==p.frozen[base+r-1]) --r;
                }
                if (l>=r) continue;
                if (!i && !s.apps) {
                    unsigned a=l,b=r;
                    if (!force && occupied.right[y]) {
                        if (a>occupied.left[y]) a=occupied.left[y];
                        if (b<occupied.right[y]) b=occupied.right[y];
                    }
                    for (unsigned x=base+l;x<base+r;++x) {
                        if (!force) bottom_pixels-=p.frozen[x]!=0;
                        bottom_pixels+=p.live[x]!=0;
                    }
                    while (a<b && !p.live[base+a]) ++a;
                    while (a<b && !p.live[base+b-1]) --b;
                    occupied.left[y]=a;
                    occupied.right[y]=a<b?b:0;
                }
                __builtin_memcpy(p.frozen+base+l,p.live+base+l,(r-l)*4);
                Underlay::include(p.queued,l,r,y);
            }
            if (!i && !s.apps && p.queued.mode) {
                foreground={};
                if (bottom_pixels) for (unsigned y=rect.top;y<rect.bottom;++y)
                    if (occupied.right[y]) Underlay::include(foreground,occupied.left[y],occupied.right[y],y);
            }
        }
    }
};
static LayerStore layers;
enum class Fallback : unsigned { none, geometry, resize, stack, popup, source, count };
struct FallbackStats {
    struct Entry { unsigned frames=0; uint64_t micros=0; };
    Entry by_reason[unsigned(Fallback::count)]{};
    void add(Fallback reason,uint64_t us) {
        if (reason==Fallback::none || reason>=Fallback::count) return;
        auto& e=by_reason[unsigned(reason)];
        __atomic_fetch_add(&e.frames,1u,__ATOMIC_RELAXED);
        __atomic_fetch_add(&e.micros,us,__ATOMIC_RELAXED);
    }
    template<class IO> void report(IO& io) const {
        const char* names[]={"","15A geometry frames:","15A resize frames:","15A stacking frames:",
                             "15A popup frames:","15A source frames:"};
        for (unsigned i=1;i<unsigned(Fallback::count);++i) {
            const auto& e=by_reason[i];
            const auto n=__atomic_load_n(&e.frames,__ATOMIC_RELAXED);
            if (!n) continue;
            io.progress(names[i],n);
            io.progress("15A fallback work ms:",__atomic_load_n(&e.micros,__ATOMIC_RELAXED)/1000);
        }
    }
};
static FallbackStats fallbacks;
static Rainbow rain,queued_rain;
// Publish queued_begin with the existing frame_ready release. The
// presenter sends a single-use timing correction in the other direction.
static uint64_t frame_begin,queued_begin;
// Written by the compositor, then frozen with the matching pixel snapshot.
struct FrameWork {
    uint64_t painted=0,copy_start=0,published=0;
    unsigned menu=0; // 1 partial, 2 rebuilt
    bool panel=false;
};
static FrameWork work,queued_work;
static int phase_adjust_us;
static uint32_t* snapshot;
static bool active;
struct Pointer {
    int x=-999,y=-999;
    unsigned edges=0,buttons=0;
    bool operator==(const Pointer&) const = default;
};
struct Events {
    Pointer latest{},queued{};
    bool enabled=false,hardware=false,quiet=false,moved=false;
    unsigned quiet_ticks=0,skips=0,beats=0,only=0;
    bool unchanged() const {
        if (rain.valid() || queued_rain.valid()) {
            // Static app stacks are eligible only if no layer needs freezing.
            if (!rain.stack.apps || !rain.valid() || !queued_rain.valid() ||
                !layers.enabled || rain.stack!=queued_rain.stack) return false;
            for (unsigned i=0;i<rain.stack.count;++i)
                if (layers.planes[i].pending.mode) return false;
        }
        return !collected.any();
    }
    bool skip(const uint32_t* shadow) {
        quiet=false;
        moved=latest!=queued;
        if (enabled && unchanged() && !sweep.changed(snapshot,shadow)) {
            sweep.advance();
            // Keep the display watchdog and health probe independent of input.
            if (!moved && ++quiet_ticks<16) { ++skips; return true; }
            quiet=true;
            if (moved) ++only; else ++beats;
        }
        queued=latest;
        quiet_ticks=0;
        return false;
    }
};
static Events events;
static void mark(int l,int r,int y) {
    if (active && r>0) collected.add(l<0 ? 0 : l,r,y);
}
}
