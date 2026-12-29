#pragma once
#include "gb203_boot.h"

namespace nvidia::rm {
// Nouveau rm/r535/rpc.c transport and rm/r570/nvrm/{gsp,rpcfn,msgfn}.h.
// The two cold boot RPCs have sequence zero inside the RPC header. Their
// outer message sequences are consecutive. All byte offsets are little endian.
constexpr unsigned slots=63, page=4096, envelope=48, header=32;
constexpr unsigned version=0x03000000, signature=0x43505256, init_done=0x1001;
using Ring=fw::BootBlock::Ring;
static_assert(sizeof(Ring)==(slots+1)*page);
struct Device {
    uint64_t bar0,bar1,bar3;
    uint32_t requester,id,subsystem,revision;
    uint64_t console_bytes;
};
static uint8_t* entry(Ring& ring,unsigned index) {
    return ring.body+(page-sizeof(fw::QueueHeader))+index*page;
}
static uint32_t load(const volatile uint8_t* p) {
    uint32_t v=0;
    for (unsigned i=0;i<4;++i) v|=uint32_t(p[i])<<(8*i);
    return v;
}
static void put(uint8_t* p,uint64_t value,unsigned bytes=4) {
    for (unsigned i=0;i<bytes;++i) p[i]=uint8_t(value>>(8*i));
}
static void seal(uint8_t* p,unsigned seq,unsigned function,unsigned size,unsigned rpc_seq=0) {
    put(p+36,seq);
    put(p+40,1);
    put(p+48,version);
    put(p+52,signature);
    put(p+56,header+size);
    put(p+60,function);
    put(p+64,UINT32_MAX);
    put(p+68,UINT32_MAX);
    put(p+72,rpc_seq);
    uint32_t sum=0;
    for (unsigned i=0;i<page;i+=4) sum^=load(p+i);
    put(p+32,sum);
}
static bool stage(fw::BootBlock& b,const Device& d) {
    auto& tx=b.command.header;
    if (tx.write || tx.read || b.status.header.write || b.status.header.read ||
        tx.count!=slots || tx.msg_size!=page || tx.entry_offset!=page ||
        !d.console_bytes || d.console_bytes>0x4000000 ||
        !d.bar0 || !d.bar1 || !d.bar3 || !d.subsystem || d.subsystem==UINT32_MAX ||
        d.id!=0x2c0210de || d.revision!=0xa1 || d.requester!=0x100) return false;
    auto* first=entry(b.command,0);
    auto* second=entry(b.command,1);
    for (unsigned i=0;i<page;++i) first[i]=second[i]=0;
    // GspSystemInfo (928 bytes). No ACPI method results or VF capabilities.
    auto* sys=first+envelope+header;
    put(sys,d.bar0,8);
    put(sys+8,d.bar1,8);
    put(sys+16,d.bar3,8);
    put(sys+32,d.requester,8);
    // NVIDIA 570.144 RmSetConsolePreservationParams and GspSystemInfo.
    put(sys+64,(d.console_bytes+65535)&~65535ULL,8);
    put(sys+72,(1ULL<<47)-4096,8);
    put(sys+80,0x92000); // NV_EP_PCFGM
    put(sys+84,0x1000);
    put(sys+88,d.id);
    put(sys+92,d.subsystem);
    put(sys+96,d.revision);
    sys[896]=1; // primary display
    seal(first,0,72,928);

    // PACKED_REGISTRY_TABLE. Disable secondary bus reset on the live
    // display and leave device identity checking enabled.
    auto* reg=second+envelope+header;
    constexpr const char* names[]={"RMSecBusResetEnable","RMForcePcieConfigSave"};
    unsigned offset=8+16*2;
    put(reg+4,2);
    for (unsigned i=0;i<2;++i) {
        auto* e=reg+8+16*i;
        put(e,offset);
        e[4]=1;
        put(e+8,i==1 ? 1 : 0);
        put(e+12,4);
        for (auto* s=names[i];*s;++s) reg[offset++]=*s;
        ++offset;
    }
    put(reg,offset);
    seal(second,1,73,offset);
    __atomic_store_n(&tx.write,2,__ATOMIC_RELEASE);
    return true;
}

enum class State { idle, timeout, invalid_queue, invalid_message, failed, unsupported, ready, answered, drained, display_fault };
constexpr unsigned get_static=65, static_size=1656;
// Nouveau rm/r570/client.c uses the R535 allocation envelope and R570
// NV0000_ALLOC_PARAMETERS. The first NVKM_RM_CLIENT id is zero.
constexpr unsigned rm_alloc=103,client_id=0xc1d00000,alloc_header=32,root_params=120;
// R570 uses rm/r535/device.c and nvrm/device.h. NV0080 has three
// 8-byte-aligned VA fields and tail padding. NV2080 is one 32-bit id.
constexpr unsigned device_id=0xde1d0000,subdevice_id=0x5d1d0000;
struct Object { unsigned parent,handle,oclass,bytes; };
constexpr Object hierarchy[]={
    {client_id,client_id,0,root_params},
    {client_id,device_id,0x80,56},
    {device_id,subdevice_id,0x2080,4},
};
constexpr unsigned levels=sizeof(hierarchy)/sizeof(hierarchy[0]);
// R570.144 ctrl2080mc.h, ctrl2080gpu.h, ctrl2080fb.h and ctrl0080gpu.h.
// Only inline, fixed-size parameters. No host pointers or continuation pages.
constexpr unsigned control_rpc=76,control_header=24,base_replies=3+2*levels;
struct Control { unsigned target,cmd,bytes; };
constexpr Control controls[]={
    {subdevice_id,0x20801701,16},          // MC_GET_ARCH_INFO
    {subdevice_id,0x20800170,4+84*4},      // GPU_GET_ENGINES_V2
    {subdevice_id,0x20801303,4+57*8},      // FB_GET_INFO_V2
    {device_id,0x00800292,4+100*4},        // GPU_GET_CLASSLIST_V2
};
constexpr unsigned control_count=sizeof(controls)/sizeof(controls[0]);
constexpr unsigned fb_keys[]={4,7,11,13};
struct Capabilities {
    unsigned done=0,valid=0,status=UINT32_MAX;
    unsigned arch=0,impl=0,revision=0,subrevision=0;
    unsigned engines=0,engine[84]{},memory[4]{},classes=0,oclass[100]{};
};
enum class Client { empty, pending, allocated, parked, failed };
struct StaticInfo {
    uint32_t regions,width;
    uint64_t bytes,bar1,bar2,non_wpr,frts;
    uint32_t uefi;
    struct Region { uint64_t base,limit,reserved; uint8_t protected_memory,compressed,iso; };
    Region region[16]{};
};
static uint64_t wide(const volatile uint8_t* p) {
    return load(p)|(uint64_t(load(p+4))<<32);
}
constexpr unsigned va_handle=0x90f10000,va_class=0x90f1;
constexpr unsigned copy_reserved=0x90f10106,set_directory=0x801813;
constexpr unsigned discovery_replies=base_replies+control_count;
struct Vram {
    uint64_t root=0;
    uint64_t snapshot_pa=0;
    bool scan_pair=false;
    unsigned completed=0,status=UINT32_MAX;
    bool pending=false,prepared=false,verified=false;
};
// R570 CE fault buffer query, A06C group, CA6F channel and A06F bind.
constexpr unsigned group_id=0xa06c0001,channel_id=0xf1f00001;
constexpr unsigned fifo_base=discovery_replies+3;
struct Channel {
    uint64_t method_pa=0;
    unsigned token=UINT32_MAX,runlist=UINT32_MAX,pri_base=UINT32_MAX;
    unsigned chram=0,pbdma=UINT32_MAX,mmu_fault_id=UINT32_MAX;
    unsigned verified_entries=0;
    bool marker_seen=false,copy_sent=false;
    bool submitted=false, copied=false;
    unsigned engine=0,method_size=0,completed=0,status=UINT32_MAX;
    bool pending=false;
};
struct FifoOp { unsigned fn,parent,object,code,bytes; };
constexpr FifoOp fifo_ops[]={
    {control_rpc,0,subdevice_id,0x20802a08,4},
    {rm_alloc,device_id,group_id,0xa06c,20},
    {rm_alloc,group_id,channel_id,0xca6f,368},
    {control_rpc,0,channel_id,0xa06f0104,4},
    {control_rpc,0,channel_id,0xc36f0108,4}, // GET_WORK_SUBMIT_TOKEN
    {control_rpc,0,subdevice_id,0x20800179,3*84*4}, // GPU_GET_ENGINE_RUNLIST_PRI_BASE
    {control_rpc,0,subdevice_id,0x20801112,3212}, // FIFO_GET_DEVICE_INFO_TABLE
    // NVOS04_FLAGS_DELAY_CHANNEL_SCHEDULING requires the channel control.
    {control_rpc,0,channel_id,0xa06f0103,2}, // enable CA6F
    {control_rpc,0,channel_id,0xa06f0103,2}, // remove from runlist
};
constexpr unsigned fifo_steps=sizeof(fifo_ops)/sizeof(fifo_ops[0]);
constexpr unsigned enable_step=fifo_steps-2,disable_step=fifo_steps-1;
struct Graphics {
    FifoOp op{};
    unsigned replies=0,status=UINT32_MAX;
    bool pending=false,scheduled=false,isolated=false,copy_scheduled=false;
    uint8_t response[3212]{};
};
struct Trace {
    Graphics graphics{};
    State state=State::idle;
    unsigned consumed=0,posted=0,read=0,events=0,fn=0,status=0,detail=0,length=0;
    unsigned first[6]{};
    unsigned display_faults=0; // latched, never resume GPU submission after an Xid
    uint64_t verified=0;
    unsigned requests=0,replies=0;
    Client client=Client::empty;
    unsigned depth=0,handles[levels]{},alloc_status=UINT32_MAX;
    StaticInfo info{};
    Capabilities caps{};
    Vram vram{};
    Channel channel{};
};
// Single boot owner. Keep the queue cursors and client after PCI restoration.
static Trace session{};
// Accept only the single outstanding fixed-size GR command. Permit
// header-only replies to writes. A read must return the entire payload.
static bool parse_gr(Trace& t,const volatile uint8_t* p) {
    auto& g=t.graphics;
    const auto& op=g.op;
    const bool alloc=op.fn==rm_alloc;
    const unsigned h=alloc ? alloc_header : control_header;
    const auto* a=p+envelope+header;
    if (!g.pending || t.fn!=op.fn || t.requests!=t.replies+1 ||
        t.consumed!=2+t.requests || load(p+72)!=t.replies ||
        op.bytes>sizeof(g.response) || load(a)!=client_id ||
        (alloc && load(a+4)!=op.parent) ||
        (t.length!=header+h && t.length!=header+h+op.bytes)) return false;
    const auto* obj=a+(alloc?4:0);
    if (load(obj+4)!=op.object || load(obj+8)!=op.code) return false;
    const auto n=load(obj+16);
    const bool full=t.length==header+h+op.bytes;
    if (n!=op.bytes && (full || n)) return false;
    g.status=load(obj+12);
    if (!alloc && !g.status && !full && op.code!=0x2080012b &&
        op.code!=0x20800a49 && op.code!=0x20800a58 &&
        op.code!=0xa06f0104 && op.code!=0xa06f0103) return false;
    if (full) for (unsigned i=0;i<op.bytes;++i) g.response[i]=a[h+i];
    g.pending=false;
    ++g.replies;
    ++t.replies;
    return true;
}
static bool parse_fifo(Trace& t,const volatile uint8_t* p) {
    auto& c=t.channel;
    if (!c.pending || c.completed>=fifo_steps || t.replies!=fifo_base+c.completed ||
        t.requests!=t.replies+1 || t.consumed!=2+t.requests || load(p+72)!=t.replies) return false;
    const auto& op=fifo_ops[c.completed];
    const bool alloc=op.fn==rm_alloc;
    const unsigned size=header+(alloc ? alloc_header : control_header);
    if (t.fn!=op.fn || (t.length!=size && t.length!=size+op.bytes)) return false;
    auto* a=p+envelope+header;
    if (load(a)!=client_id || (alloc && load(a+4)!=op.parent)) return false;
    if (alloc) a+=4;
    if (load(a+4)!=op.object || load(a+8)!=op.code) return false;
    const auto status=load(a+12),bytes=load(a+16);
    if (bytes!=op.bytes && (t.length!=size || bytes)) return false;
    if (!status && (c.completed==0 || c.completed==4)) {
        if (t.length!=size+4) return false;
        if (!c.completed) c.method_size=load(a+control_header);
        else c.token=load(a+control_header);
    }
    if (!status && c.completed==5) {
        const auto* v=a+control_header;
        if (t.length!=size+op.bytes || load(v)!=c.engine) return false;
        c.pri_base=load(v+84*4);
        c.runlist=load(v+168*4);
    }
    if (!status && c.completed==6) {
        // R570 gsp_abi_check.c: 12-byte header and 32 inline 100-byte entries.
        // Only accept a CHRAM base for the previously queried runlist and PRI.
        const auto* v=a+control_header;
        if (t.length!=size+op.bytes || load(v) || load(v+4)>32 || v[8]>1) return false;
        for (unsigned i=0;i<load(v+4);++i) {
            const auto* e=v+12+100*i;
            if (load(e+3*4)!=c.runlist || load(e+11*4)!=c.pri_base) continue;
            const auto base=load(e+14*4);
            if (c.chram && c.chram!=base) return false;
            c.chram=base;
            c.mmu_fault_id=load(e+4*4);
            if (load(e+80) && load(e+80)<=2) c.pbdma=load(e+64);
        }
    }
    c.status=status;
    c.pending=false;
    if (!status) ++c.completed;
    ++t.replies;
    return true;
}
static bool parse_memory(Trace& t,const volatile uint8_t* p) {
    auto& m=t.vram;
    if (!m.pending || m.completed>=3 || t.replies!=discovery_replies+t.graphics.replies+m.completed ||
        t.requests!=t.replies+1 || t.consumed!=2+t.requests || load(p+72)!=t.replies)
        return false;
    const auto* a=p+envelope+header;
    if (!m.completed) {
        if (t.fn!=rm_alloc || (t.length!=header+alloc_header+48 && t.length!=header+alloc_header) ||
            load(a)!=client_id || load(a+4)!=device_id || load(a+8)!=va_handle ||
            load(a+12)!=va_class || load(a+20)!=48) return false;
        m.status=load(a+16);
    } else {
        const bool copy=m.completed==1;
        const unsigned size=copy ? 184 : 32;
        if (t.fn!=control_rpc || t.length<header+control_header ||
            load(a)!=client_id || load(a+4)!=(copy ? va_handle : device_id) ||
            load(a+8)!=(copy ? copy_reserved : set_directory) ||
            (t.length!=header+control_header+size && t.length!=header+control_header) ||
            (load(a+16)!=size && (t.length!=header+control_header || load(a+16)!=0))) return false;
        m.status=load(a+12);
    }
    m.pending=false;
    ++t.replies;
    if (!m.status) ++m.completed;
    return true;
}

static bool parse_control(Trace& t,const volatile uint8_t* p) {
    auto& c=t.caps;
    if (c.done>=control_count || t.client!=Client::allocated || t.depth!=levels ||
        t.replies!=base_replies+c.done || t.requests!=t.replies+1 ||
        t.consumed!=2+t.requests || load(p+72)!=t.replies ||
        t.length<header+control_header) return false;
    const auto& spec=controls[c.done];
    const auto* a=p+envelope+header;
    if (load(a)!=client_id || load(a+4)!=spec.target || load(a+8)!=spec.cmd) return false;
    c.status=load(a+12);
    const auto bytes=t.length-header-control_header;
    // A rejected optional query may return only the envelope.
    if (bytes!=spec.bytes && !(c.status && !bytes)) return false;
    if (!c.status) {
        if (load(a+16)!=spec.bytes) return false;
        const auto* v=a+control_header;
        const unsigned n=load(v);
        switch (c.done) {
        case 0:
            c.arch=n; c.impl=load(v+4); c.revision=load(v+8); c.subrevision=v[12];
            break;
        case 1:
            if (n>84) return false;
            c.engines=n;
            for (unsigned i=0;i<n;++i) c.engine[i]=load(v+4+i*4);
            break;
        case 2:
            if (n!=4) return false;
            for (unsigned i=0;i<n;++i) {
                if (load(v+4+i*8)!=fb_keys[i]) return false;
                c.memory[i]=load(v+8+i*8);
            }
            break;
        case 3:
            if (n>100) return false;
            c.classes=n;
            for (unsigned i=0;i<n;++i) c.oclass[i]=load(v+4+i*4);
            break;
        }
        c.valid|=1u<<c.done;
    }
    ++c.done;
    ++t.replies;
    return true;
}

// Firmware publishes the reply producer and command consumer in the status
// header. Never follow firmware-provided offsets or execute sequencer commands.
// R570 rpc_os_error_log_v17_00. Consume only the documented one-page
// format. Copy the entire bounded string before returning its slot to GSP.
// The USB logger accepts at most 120 characters on each line.
constexpr unsigned error_log_bytes=12+256+4;
template<class IO>
static void log_error(IO& io,const volatile uint8_t* data) {
    io.progress("16A.1 Xid:",load(data));
    io.progress("16A.1 runlist:",load(data+4));
    io.progress("16A.1 channel:",load(data+8));
    io.progress("16A.1 previous Xid:",load(data+268));
    if constexpr (requires {io.checkpoint("");}) {
        char line[120]="16A.1 firmware text | ";
        constexpr unsigned prefix=sizeof("16A.1 firmware text | ")-1;
        unsigned n=prefix;
        for (unsigned i=0;i<256;++i) {
            const auto c=data[12+i];
            if (!c) break;
            line[n++]=c>=32 && c<127 ? char(c) : ' ';
            if (n==sizeof(line)-1) {
                line[n]=0;
                io.checkpoint(line);
                n=prefix;
            }
        }
        if (n>prefix) { line[n]=0; io.checkpoint(line); }
    }
}
template<class IO>
static State poll(fw::BootBlock& b,IO& io,Trace& t,bool drain=false,bool live_display=false) {
    auto& q=b.status.header;
    unsigned waits=0;
    while (t.events<128) {
        if (io.expired()) return State::timeout;
        const auto previous=t.consumed;
        t.posted=__atomic_load_n(&q.write,__ATOMIC_ACQUIRE);
        t.consumed=__atomic_load_n(&q.read,__ATOMIC_ACQUIRE);
        t.verified=__atomic_load_n(&b.wpr.verified,__ATOMIC_RELAXED);
        if (t.posted>=slots || t.consumed>2+t.requests || t.consumed<previous) return State::invalid_queue;
        if (previous!=t.consumed) io.progress("NVIDIA 8D commands consumed:",t.consumed);
        if (t.read==t.posted) {
            if (drain) return live_display && t.display_faults ? State::display_fault : State::drained;
            if (waits++==2000) return State::timeout;
            io.delay();
            continue;
        }
        if (q.version || q.size!=fw::ring_bytes || q.msg_size!=page ||
            q.count!=slots || q.entry_offset!=page || q.rx_offset!=32)
            return State::invalid_queue;
        const volatile auto* p=entry(b.status,t.read);
        t.length=load(p+56);
        t.fn=load(p+60);
        if (t.events<6) io.progress("NVIDIA 8D incoming RPC:",t.fn);
        t.status=load(p+64);
        t.detail=load(p+68);
        if (t.events<6) t.first[t.events]=t.fn;
        if (load(p+48)!=version || load(p+52)!=signature ||
            t.length<header || t.length>16*page-envelope) return State::invalid_message;
        unsigned count=(envelope+t.length+page-1)/page;
        if (count>(t.posted+slots-t.read)%slots || load(p+40)!=count)
            return State::invalid_message;
        // 12D.2 saw an RM_ALLOC response with a generic error in both
        // RPC result fields. Only a matching display allocation reply may
        // retire this request. The caller still sees a failed allocation.
        auto& g=t.graphics;
        const auto& op=g.op;
        const bool display_alloc=g.pending && op.fn==rm_alloc && op.parent==0xca700000 &&
            op.object==(op.code<<16) &&
            (((op.code==0xca7d || op.code==0xca7e) && op.bytes==40) ||
             (op.code==0xca7a && op.bytes==16));
        if (display_alloc && t.fn==rm_alloc) {
            io.progress("15A allocation class requested:",op.code);
            io.progress("15A RPC result:",t.status);
            io.progress("15A RPC private result:",t.detail);
            io.progress("15A RPC length:",t.length);
            io.progress("15A RPC sequence:",load(p+72));
            if (t.length>=header+alloc_header) {
                const auto* a=p+envelope+header;
                io.progress("15A reply client:",load(a));
                io.progress("15A reply parent:",load(a+4));
                io.progress("15A reply object:",load(a+8));
                io.progress("15A reply class:",load(a+12));
                io.progress("15A inner allocation status:",load(a+16));
                io.progress("15A allocation parameter bytes:",load(a+20));
            }
        }
        const bool rejected=display_alloc && t.fn==rm_alloc && t.status==0xffff &&
            t.detail==0xffff && t.length==header+alloc_header+op.bytes;
        if (t.fn==0x1006) {
            const auto* data=p+envelope+header;
            if (t.length>=header+4) t.detail=load(data);
            if (t.length!=header+error_log_bytes || count!=1) return State::failed;
            log_error(io,data);
            // An unsolicited display error is not a reply. Return this event
            // exactly once so the two disable replies can be received. Never
            // step over a failed request, malformed record or memory fault.
            if (!drain || !live_display || t.status || t.detail!=56 || t.display_faults>=4 ||
                t.state!=State::ready || t.client!=Client::allocated ||
                t.requests!=t.replies || t.consumed!=2+t.requests ||
                t.channel.pending || t.vram.pending || g.pending ||
                !g.scheduled || !g.copy_scheduled) return State::failed;
            ++t.display_faults;
        }
        if ((t.status && !rejected) || t.fn==0x1004 || t.fn==0x1005) return State::failed;
        if (t.fn==0x1002) return State::unsupported;
        if (t.graphics.pending && (t.fn==rm_alloc || t.fn==control_rpc)) {
            if (!parse_gr(t,p)) return State::invalid_message;
            if (rejected) {
                if (!g.status) g.status=t.status;
                io.progress("15A matched failed allocation, status:",g.status);
            }
        } else if (t.channel.pending && (t.fn==rm_alloc || t.fn==control_rpc)) {
            if (!parse_fifo(t,p)) return State::invalid_message;
        } else if (t.vram.pending && (t.fn==rm_alloc || t.fn==control_rpc)) {
            if (!parse_memory(t,p)) return State::invalid_message;
        } else if (t.fn==control_rpc) {
            if (!parse_control(t,p)) return State::invalid_message;
        } else if (t.fn==rm_alloc) {
            if (t.client!=Client::pending || t.depth>=levels || t.replies!=3+2*t.depth ||
                t.requests!=t.replies+1 || t.consumed!=2+t.requests || load(p+72)!=t.replies)
                return State::invalid_message;
            const auto& object=hierarchy[t.depth];
            if (t.length!=header+alloc_header && t.length!=header+alloc_header+object.bytes)
                return State::invalid_message;
            const auto* a=p+envelope+header;
            t.alloc_status=load(a+16);
            if (t.alloc_status) return State::failed;
            if (load(a)!=client_id || load(a+4)!=object.parent || load(a+8)!=object.handle ||
                load(a+12)!=object.oclass || load(a+20)!=object.bytes) return State::invalid_message;
            t.handles[t.depth++]=object.handle;
            t.client=Client::allocated;
            ++t.replies;
        } else if (t.fn==get_static) {
            // R570 gsp_abi_check.c. Copy fields before returning this slot.
            // The response fits one page. Never follow firmware pointers.
            if (t.requests>base_replies || t.client==Client::pending || t.requests!=t.replies+1 || t.consumed!=2+t.requests ||
                t.length!=header+static_size || load(p+72)!=t.replies)
                return State::invalid_message;
            const auto* s=p+envelope+header;
            StaticInfo info{load(s+344),load(s+1240),wide(s+1224),wide(s+1536),
                            wide(s+1544),wide(s+1640),wide(s+1648),s[1614]};
            if (info.regions>16 || info.uefi>1) return State::invalid_message;
            for (unsigned j=0;j<info.regions;++j) {
                const auto* f=s+352+j*48;
                info.region[j]={wide(f),wide(f+8),wide(f+16),f[30],f[28],f[29]};
            }
            t.info=info;
            ++t.replies;
        } else if (t.fn==init_done && t.requests) return State::invalid_message;
        else if (t.fn<0x1000) return State::unsupported;
        ++t.events;
        t.read=(t.read+count)%slots;
        __atomic_store_n(&b.command.header.read,t.read,__ATOMIC_RELEASE);
        if (t.fn==init_done) return t.consumed==2 ? State::ready : State::invalid_queue;
        if (t.fn==get_static || t.fn==rm_alloc || t.fn==control_rpc) return State::answered;
    }
    return State::unsupported;
}

// Three baseline queries, then a liveness query after each allocation.
// Never reuse an entry or retry an uncertain allocation.
template<class IO>
static State send(fw::BootBlock& b,IO& io,Trace& t,bool allocate) {
    const unsigned index=2+t.requests;
    if (t.depth>levels || t.client!=(t.depth ? Client::allocated : Client::empty))
        return State::invalid_queue;
    for (unsigned i=0;i<t.depth;++i)
        if (t.handles[i]!=hierarchy[i].handle) return State::invalid_queue;
    const bool allowed=allocate ? t.depth<levels && t.requests==3+2*t.depth :
        (t.depth ? t.requests==2+2*t.depth : t.requests<3);
    if (!allowed || t.state!=State::ready || t.replies!=t.requests ||
        t.consumed!=index || b.command.header.write!=index ||
        __atomic_load_n(&b.status.header.read,__ATOMIC_ACQUIRE)!=index)
        return State::invalid_queue;
    if (allocate) t.alloc_status=UINT32_MAX;
    State st=poll(b,io,t,true);
    if (st!=State::drained) return st;
    auto* p=entry(b.command,index);
    for (unsigned i=0;i<page;++i) p[i]=0;
    if (allocate) {
        const auto& object=hierarchy[t.depth];
        auto* a=p+envelope+header;
        put(a,client_id);
        put(a+4,object.parent);
        put(a+8,object.handle);
        put(a+12,object.oclass);
        put(a+20,object.bytes);
        if (!t.depth) {
            put(a+alloc_header,client_id);
            put(a+alloc_header+4,UINT32_MAX);
        } else if (t.depth==1) put(a+alloc_header+4,t.handles[0]); // hClientShare
        // Device and subdevice index zero, default flags and VA mode.
        seal(p,index,rm_alloc,alloc_header+object.bytes,t.requests);
    } else seal(p,index,get_static,static_size,t.requests);
    if (io.expired()) return State::timeout;
    if (allocate) t.client=Client::pending;
    ++t.requests;
    __atomic_store_n(&b.command.header.write,index+1,__ATOMIC_RELEASE);
    io.notify();
    return poll(b,io,t);
}
template<class IO>
static State query(fw::BootBlock& b,IO& io,Trace& t) { return send(b,io,t,false); }
template<class IO>
static State allocate_next(fw::BootBlock& b,IO& io,Trace& t) {
    const State result=send(b,io,t,true);
    if (t.client==Client::pending) t.client=Client::failed;
    return result;
}
template<class IO>
static State discover(fw::BootBlock& b,IO& io,Trace& t) {
    const unsigned i=t.caps.done,index=2+t.requests;
    if (i>=control_count || t.state!=State::ready || t.client!=Client::allocated ||
        t.depth!=levels || t.alloc_status || t.requests!=base_replies+i || t.replies!=t.requests ||
        t.consumed!=index || b.command.header.write!=index ||
        __atomic_load_n(&b.status.header.read,__ATOMIC_ACQUIRE)!=index) return State::invalid_queue;
    for (unsigned j=0;j<levels;++j)
        if (t.handles[j]!=hierarchy[j].handle) return State::invalid_queue;
    const auto state=poll(b,io,t,true);
    if (state!=State::drained) return state;
    const auto& spec=controls[i];
    auto* p=entry(b.command,index);
    for (unsigned j=0;j<page;++j) p[j]=0;
    auto* a=p+envelope+header;
    put(a,t.handles[0]); put(a+4,spec.target); put(a+8,spec.cmd); put(a+16,spec.bytes);
    if (i==2) {
        auto* v=a+control_header;
        put(v,4);
        for (unsigned j=0;j<4;++j) put(v+4+j*8,fb_keys[j]);
    }
    seal(p,index,control_rpc,control_header+spec.bytes,t.requests);
    if (io.expired()) return State::timeout;
    t.caps.status=UINT32_MAX;
    ++t.requests;
    __atomic_store_n(&b.command.header.write,index+1,__ATOMIC_RELEASE);
    io.notify();
    return poll(b,io,t);
}
static bool park(Trace& t,bool restored) {
    if (t.client!=Client::allocated) return false;
    const auto& c=t.channel;
    const unsigned fifo_replies=c.completed+(c.status!=UINT32_MAX && c.status!=0);
    bool ok=restored && t.depth==levels && t.caps.done==control_count && !t.vram.pending &&
            !c.pending && c.completed!=fifo_steps-1 && (!fifo_replies || (t.vram.completed==3 && t.vram.verified)) &&
            !t.graphics.pending && !t.graphics.scheduled && !t.graphics.copy_scheduled &&
            t.requests==discovery_replies+t.graphics.replies+t.vram.completed+(t.vram.status!=UINT32_MAX && t.vram.status!=0)+fifo_replies &&
            t.replies==t.requests && t.consumed==2+t.requests && t.alloc_status==0;
    for (unsigned i=0;i<levels;++i) ok=ok && t.handles[i]==hierarchy[i].handle;
    t.client=ok ? Client::parked : Client::failed;
    return ok;
}
}
