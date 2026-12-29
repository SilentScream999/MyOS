#pragma once
#include <stdint.h>

// Live 5080 diagnostics only. All producers and the interval callback run
// under the kernel gate with IRQ handoff disabled. No output on that path.
namespace nvidia::latency {
// Leave space in the 64 KiB trace for native flip samples, F10 and recovery
// even if every recorded gap also has a kernel gate row.
constexpr unsigned detail_limit=48;
struct Span {
    uint64_t start=0,end=0;
    uint64_t overlap(Span other) const {
        const auto a=start>other.start?start:other.start;
        const auto b=end<other.end?end:other.end;
        return b>a ? b-a : 0;
    }
};
struct Slice {
    Span time;
    unsigned cpu=0,pid=~0u;
    char task[17]{};
};
struct Batch {
    uint64_t start=0,write=0,flush=0,verify=0,end=0;
    unsigned pid=~0u,sectors=0;
    bool ok=false;
};
struct Sample {
    unsigned frame=0,batch=0,waiter=0;
    uint64_t end=0,usb=0,compositor=0,presenter=0,blocked=0,writer=0,peak=0;
    Slice owner{},holder{};
};
struct Line {
    char text[121]{};
    unsigned n=0;
    void word(const char* s) {
        if (n && n<120) text[n++]=' ';
        while (*s && n<120) {
            const char ch=*s++;
            text[n++]=ch>='!' && ch<='~' ? ch : '_';
        }
    }
    void number(uint64_t v) {
        char buf[21]{};
        unsigned k=20;
        do { buf[--k]=char('0'+v%10); v/=10; } while (v);
        word(buf+k);
    }
};
struct Capture {
    static constexpr unsigned history=128,limit=24;
    uint64_t origin=0,scale=0;
    unsigned compositor=0,presenter=0;
    bool active=false,gate=false;
    Batch saves[limit]{};
    unsigned batches=0,skipped=0;
    Slice holds[history]{},waits[history]{};
    unsigned held=0,waited=0;
    Sample rows[detail_limit]{};
    unsigned used=0,ordinary_usb=0,late_usb=0,late_writer=0,short_history=0;
    void start(uint64_t now,uint64_t per_us,unsigned comp,unsigned pres,bool observe) {
        origin=now;scale=per_us;compositor=comp;presenter=pres;gate=observe;
        active=scale!=0;
    }
    Batch* begin(uint64_t now,unsigned pid,unsigned sectors) {
        if (!active || now<origin) return nullptr;
        if (batches==limit) { ++skipped;return nullptr; }
        auto& b=saves[batches++];
        b.start=now;b.pid=pid;b.sectors=sectors;
        return &b;
    }
    void observe(bool wait,unsigned cpu,unsigned pid,const char* name,uint64_t a,uint64_t b) {
        if (a<origin) a=origin;
        if (!active || b<=a || b-a<100*scale) return;
        if (wait && cpu!=compositor && cpu!=presenter) return;
        auto& slot=wait ? waits[waited++%history] : holds[held++%history];
        slot.time={a,b}; slot.cpu=cpu;slot.pid=pid;
        unsigned i=0;
        if (name && !wait) for (;i<16 && name[i];++i) slot.task[i]=name[i];
        slot.task[i]=0;
    }
    void interval(unsigned frame,uint64_t start,uint64_t end,bool late) {
        if (!active || start<origin || end<=start) return;
        const Span gap{start,end};
        // Batches are serialized by the single trace writer. An in-flight
        // save contributes only the portion already elapsed.
        uint64_t usb=0,largest=0;
        unsigned id=0;
        for (unsigned i=batches;i;--i) {
            const auto& b=saves[i-1];
            if (b.end && b.end<=start) break;
            const auto part=gap.overlap({b.start,b.end?b.end:end});
            usb+=part;
            if (part>largest) { id=i;largest=part; }
        }
        if (!late) { if (usb) ++ordinary_usb;return; }
        if (usb) ++late_usb;
        Sample s{};
        s.frame=frame;s.end=end;s.batch=id;s.usb=usb;
        const auto wc=waited<history?waited:history,hc=held<history?held:history;
        if ((held>history && holds[held%history].time.start>start) ||
            (waited>history && waits[waited%history].time.start>start)) ++short_history;
        Span longest{};
        for (unsigned i=0;i<wc;++i) {
            const auto& w=waits[i];
            auto duration=gap.overlap(w.time);
            auto& peak=w.cpu==presenter ? s.presenter : s.compositor;
            if (duration>peak) peak=duration;
            if (duration>longest.end-longest.start) {
                longest={w.time.start>start?w.time.start:start,w.time.end<end?w.time.end:end};
                s.waiter=w.cpu;
            }
        }
        // Attribute only the intersection of a wait and a different CPU's
        // ownership. A sleeping USB task is not automatically a blocker.
        for (unsigned i=0;i<hc;++i) {
            const auto& h=holds[i];
            auto duration=gap.overlap(h.time);
            if (!duration) continue;
            if (duration>s.peak) { s.peak=duration;s.holder=h; }
            if (h.cpu==s.waiter) continue;
            const auto part=longest.overlap(h.time);
            if (part>s.blocked) { s.blocked=part;s.owner=h; }
            if (part && id && saves[id-1].pid!=~0u && h.pid==saves[id-1].pid) {
                const auto& b=saves[id-1];
                const Span slice{h.time.start>longest.start?h.time.start:longest.start,
                                 h.time.end<longest.end?h.time.end:longest.end};
                s.writer+=slice.overlap({b.start,b.end?b.end:end});
            }
        }
        if (s.writer) ++late_writer;
        if (used<detail_limit) rows[used++]=s;
    }
    uint64_t us(uint64_t a,uint64_t b) const {return a && b>a && scale ? (b-a)/scale : 0;}
    template<class IO> void report(IO& io) const {
        io.progress("15A gate observer enabled:",gate);
        io.progress("15A trace saves:",batches);
        io.progress("15A untracked saves:",skipped);
        io.progress("15A ordinary with trace save:",ordinary_usb);
        io.progress("15A late with trace save:",late_usb);
        io.progress("15A late with writer blocking longest wait:",late_writer);
        io.progress("15A late with short gate history:",short_history);
        io.checkpoint("USB id PID sectors startUs lockUs writeUs flushUs readUs status");
        for (unsigned i=0;i<batches;++i) {
            const auto& b=saves[i];
            Line l{};l.word("USB");l.number(i+1);l.number(b.pid);l.number(b.sectors);
            l.number(us(origin,b.start));l.number(us(b.start,b.write));l.number(us(b.write,b.flush));
            l.number(us(b.flush,b.verify));l.number(us(b.verify,b.end));
            l.word(!b.end?"pending":b.ok?"ok":"failed");
            io.checkpoint(l.text);
        }
        io.checkpoint("Lock frame endUs save saveUs compUs presUs waitCPU ownerCPU PID blockUs writerUs peakCPU peakPID peakUs");
        // Emit each name once. No references to task objects survive a switch.
        unsigned known[16]{},names=0;
        auto identify=[&](const Slice& h) {
            if (names==16 || !h.task[0] || h.pid==~0u) return;
            for (unsigned j=0;j<names;++j) if (known[j]==h.pid) return;
            known[names++]=h.pid;
            Line label{};label.word("Task");label.number(h.pid);label.word(h.task);
            io.checkpoint(label.text);
        };
        for (unsigned i=0;i<used;++i) {
            const auto& r=rows[i];
            identify(r.owner);identify(r.holder);
            Line l{};l.word("Lock");l.number(r.frame);l.number(us(origin,r.end));l.number(r.batch);
            auto duration=[&](uint64_t cycles) {
                const auto value=cycles/scale;l.number(value>65535?65535:value);
            };
            duration(r.usb);duration(r.compositor);duration(r.presenter);
            if (r.compositor || r.presenter) l.number(r.waiter);else l.word("-");
            auto owner=[&](const Slice& h) {
                if (!h.time.end) {l.word("-");l.word("-");return;}
                l.number(h.cpu);
                if (h.pid==~0u) l.word("-");else l.number(h.pid);
            };
            owner(r.owner);duration(r.blocked);duration(r.writer);
            owner(r.holder);duration(r.peak);
            io.checkpoint(l.text);
        }
    }
};
static Capture live{};
}
