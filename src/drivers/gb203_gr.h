#pragma once
#include "gb203_shader.h"
namespace nvidia::gr {
using namespace rm;
constexpr unsigned golden=0xf1f00009,three_d=0xce970009,compute=0xcec00002;
constexpr unsigned query=0x20800a32,promote=0x2080012b;
constexpr uint64_t pool=0x340000000ULL,ctx_va=0x220000000ULL;
constexpr uint64_t scratch=pool+(1u<<29);
constexpr unsigned span=vram::span;
struct Buffer {
    unsigned id,index;
    uint64_t offset=0,size=0;
    bool initialize() const { return id<3 || id>=9; }
};
// r535_gr_get_ctxbuf_info and r570_gr_get_ctxbufs_and_zcull_info.
// MAIN and PATCH are per channel. The two channels share global buffers.
struct Plan {
    Buffer buf[11]={{0,0},{2,16},{3,17},{4,18},{5,19},{6,20},{9,23},{10,24},{11,24},{0,0},{2,16}};
    uint64_t used=0;
    bool build(const uint8_t* reply) {
        if (used) return false;
        for (auto& b:buf) {
            uint64_t size=load(reply+8*b.index),align=load(reply+8*b.index+4);
            if (!size || size>(1u<<28) || align>(1u<<28) || (align&(align-1))) return false;
            if (b.id==0) size=((size+4095)&~4095ULL)+0x40000;
            if (b.initialize() && size>32u*1024*1024) return false;
            uint64_t min=size>=(1u<<21) ? 1u<<21 : span;
            if (b.id==5) while (min<size) min*=2;
            if (align<min) align=min;
            b.offset=(used+align-1)&~(align-1);
            b.size=size;
            used=b.offset+((size+span-1)&~(span-1));
            if (used>(1u<<29)) return false;
        }
        return true;
    }
    uint64_t leaf(unsigned slot) const {
        uint64_t off=slot*uint64_t(span);
        for (auto& b:buf) if (off>=b.offset && off<b.offset+b.size)
            return (pool+off)|(b.id>=10 ? 0xb1 : 0x91); // privileged RO/RW
        return 0;
    }
    void encode(uint8_t* v,bool bootstrap) const {
        put(v,1); put(v+12,client_id); put(v+16,bootstrap ? golden : channel_id);
        unsigned count=0;
        for (unsigned i=0;i<11;++i) {
            auto& b=buf[i];
            if (bootstrap ? i>=9 : (i<2 || b.id==11)) continue;
            auto* e=v+48+32*count++;
            const bool init=b.initialize() && (bootstrap || i>=9);
            if (b.id!=10 || !bootstrap) put(e+8,ctx_va+b.offset,8);
            if (init) {
                put(e,pool+b.offset,8); put(e+16,b.size,8); put(e+24,4);
            }
            put(e+28,b.id,2); e[30]=init; e[31]=b.id==10 && init;
        }
        put(v+40,count);
    }
    template<class Window,class IO>
    bool stage(Window& w,IO& io,const Trace& t) const {
        const auto root=t.vram.root;
        if (!used || !t.graphics.isolated || !vram::eligible(t) ||
            root!=t.info.region[1].limit+1-3*span || pool<t.info.region[1].base ||
            scratch+(1u<<28)>(t.vram.scan_pair?vram::layer_base(root,0)-span:vram::program_base(root))) return false;
        if (t.vram.scan_pair) {
            auto* table=w.page(vram::layer_table(root));
            if (!table || io.expired()) return false;
            for (unsigned k=0;k<span/8;++k) {
                const auto entry=vram::layer_leaf(root,k);
                table[2*k]=uint32_t(entry); table[2*k+1]=uint32_t(entry>>32);
            }
            __asm__ volatile("mfence" ::: "memory");
            for (unsigned k=0;k<span/8;++k)
                if ((uint64_t(table[2*k+1])<<32|table[2*k])!=vram::layer_leaf(root,k)) return false;
        }
        if (!stage_motion(w,io,root)) return false;
        // The mixed Glass program now has its own page, separate from
        // completion words, the palette and the CE smoke-test area.
        auto* program=w.page(vram::program_base(root));
        if (!program || io.expired()) return false;
        auto instruction=[](unsigned i) {
            constexpr unsigned first=(layer_code-rainbow_code)/4;
            if (i>=first && i<first+sizeof(layer_binary)/4) return layer_binary[i-first];
            return i<sizeof(rainbow_binary)/4 ? rainbow_binary[i] : 0u;
        };
        for (unsigned i=0;i<span/4;++i) program[i]=instruction(i);
        __asm__ volatile("mfence" ::: "memory");
        for (unsigned i=0;i<span/4;++i)
            if (program[i]!=instruction(i)) return false;
        // No valid pixel has the poison's alpha byte. Flush each page
        // before the GPU can see its mapping.
        for (unsigned j=0;j<2*vram::frame_pages;++j) {
            if (io.expired()) return false;
            const auto base=j<vram::frame_pages ? vram::frame_base(root) : vram::composed_base(root);
            auto* p=w.page(base+(j%vram::frame_pages)*span);
            if (!p) return false;
            for (unsigned k=0;k<span/4;++k) p[k]=guard;
            __asm__ volatile("mfence" ::: "memory");
            if (p[0]!=guard || p[span/4-1]!=guard) return false;
        }
        // Poison both visible edges and the padding boundaries of each row.
        static_assert(vram::display_pitch==16384 && vram::console_end==1440*16384);
        for (unsigned j=0;j<vram::console_end/span;++j) {
            if (io.expired()) return false;
            auto* p=w.page(vram::back_base(root)+j*span);
            if (!p) return false;
            for (unsigned k=0;k<span/4;k+=4096) {
                p[k]=guard;
                p[k+2559]=guard;
                p[k+2560]=guard;
                p[k+4095]=guard;
            }
            __asm__ volatile("mfence" ::: "memory");
            if (p[0]!=guard || p[span/4-1]!=guard) return false;
        }
        // Isolate both channels, their USERD slots and the two private LPTs.
        constexpr unsigned pages[]={3,4,5,6,7,8+vram::frame_pages};
        for (unsigned j : pages) {
            auto* p=w.page(root-j*span);
            if (!p || io.expired()) return false;
            auto value=[&](unsigned k)->uint64_t {
                if (j==6) return leaf(k);
                if (j==7 && k<4096) return (scratch+uint64_t(k)*span)|0x81;
                return 0;
            };
            for (unsigned k=0;k<span/8;++k) {
                const auto addr=value(k);
                p[2*k]=uint32_t(addr); p[2*k+1]=uint32_t(addr>>32);
            }
            __asm__ volatile("mfence" ::: "memory");
            for (unsigned k=0;k<span/8;++k)
                if ((uint64_t(p[2*k+1])<<32|p[2*k])!=value(k)) return false;
        }
        for (auto& b:buf) if (b.initialize()) {
            for (unsigned off=0;off<b.size;off+=span) {
                auto* p=w.page(pool+b.offset+off);
                if (!p || io.expired()) return false;
                for (unsigned i=0;i<span/4;++i) p[i]=0;
                __asm__ volatile("mfence" ::: "memory");
                if (p[0] || p[span/4-1]) return false;
            }
        }
        return true;
    }
};

// One request at a time, no retries and no wrap of the 63-slot boot ring.
template<class IO,class Fill>
static State rpc(fw::BootBlock& block,IO& io,Trace& t,FifoOp op,Fill fill) {
    auto& g=t.graphics;
    const unsigned seq=2+t.requests;
    if (seq>=slots-1 || t.client!=Client::allocated || t.state!=State::ready ||
        t.caps.done!=control_count || !vram::eligible(t) || g.pending ||
        t.channel.pending || t.vram.pending || t.replies!=t.requests ||
        t.requests!=discovery_replies+t.vram.completed+g.replies ||
        t.consumed!=seq || block.command.header.write!=seq ||
        __atomic_load_n(&block.status.header.read,__ATOMIC_ACQUIRE)!=seq ||
        (op.fn!=rm_alloc && op.fn!=control_rpc) || op.bytes>sizeof(g.response)) return State::invalid_queue;
    for (unsigned k=0;k<levels;++k) if (t.handles[k]!=hierarchy[k].handle) return State::invalid_queue;
    auto drained=poll(block,io,t,true);
    if (drained!=State::drained) return drained;
    auto* p=entry(block.command,seq);
    for (unsigned i=0;i<page;++i) p[i]=0;
    auto* a=p+envelope+header;
    const bool alloc=op.fn==rm_alloc;
    const unsigned bytes=alloc ? alloc_header : control_header;
    put(a,client_id);
    if (alloc) put(a+4,op.parent);
    auto* object=a+(alloc?4:0);
    put(object+4,op.object); put(object+8,op.code); put(object+16,op.bytes);
    fill(a+bytes);
    // After a display fault only the existing CE and GR shutdown RPCs
    // are permitted. Reject an enable or any other command before PUT.
    if (t.display_faults && (op.fn!=control_rpc || op.code!=0xa06f0103 ||
        (op.object!=channel_id && op.object!=0xf1f00003) || op.bytes!=2 ||
        a[bytes] || a[bytes+1])) return State::failed;
    seal(p,seq,op.fn,bytes+op.bytes,t.requests);
    if (io.expired()) return State::timeout;
    g.pending=true; g.op=op; g.status=UINT32_MAX;
    ++t.requests;
    __atomic_store_n(&block.command.header.write,seq+1,__ATOMIC_RELEASE);
    io.notify();
    const auto state=poll(block,io,t);
    io.progress("9 RM operation:",op.code);
    io.progress("9 RM status:",g.status);
    return state;
}
constexpr FifoOp ctrl(unsigned target,unsigned cmd,unsigned size) {
    return {control_rpc,0,target,cmd,size};
}
constexpr FifoOp alloc(unsigned parent,unsigned object,unsigned cls,unsigned size) {
    return {rm_alloc,parent,object,cls,size};
}
static void channel_args(uint8_t* v,const Trace& t,bool bootstrap,uint64_t method) {
    const auto root=t.vram.root,inst=root-(bootstrap?4:2)*span;
    const unsigned id=bootstrap?1:2;
    put(v+8,vram::va+(bootstrap?2:1)*span,8); put(v+16,512);
    // Both channels are initially unscheduled. Only the user channel runs.
    put(v+20,(1u<<21)|(id<<8)|(1u<<7)|(1u<<6)|(bootstrap?32:0));
    if (bootstrap) put(v+28,va_handle);
    put(v+128,1);
    channel::memory(v+144,inst,4096);
    channel::memory(v+168,root-2*span+4096+id*512,512);
    channel::memory(v+192,inst,512);
    channel::memory(v+216,method,t.channel.method_size,true);
    put(v+244,bootstrap ? 0x15 : 0x14);
}
}
