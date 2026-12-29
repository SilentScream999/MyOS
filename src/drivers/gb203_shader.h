#pragma once
#include "gb203_channel.h"
#include "display_pacing.h"

namespace nvidia::gr {
static bool selected=false;
constexpr unsigned code=0x1000,constant=0x2000,descriptor=0x3000,result=0x4000,release=0x5000;
constexpr uint64_t local=0x240000000ULL,signal=0x509b0001509b0002ULL;
constexpr unsigned guard=0xd191cafe;
constexpr uint32_t binary[]={
#include "gb203_probe.inc"
};
static_assert(sizeof(binary)==384 && vram::va+result==0x200004000ULL);
constexpr unsigned gradient_code=0x6000,gradient_qmd=0x3400,gradient_release=0x5100;
constexpr uint64_t gradient_signal=0x509c0001509c0002ULL;
constexpr uint32_t gradient_binary[]={
#include "gb203_gradient.inc"
};
constexpr uint32_t motion_binary[]={
#include "gb203_motion.inc"
};
constexpr uint32_t rainbow_binary[]={
#include "gb203_rainbow.inc"
};
constexpr unsigned rainbow_code=20*vram::span,palette=0xf000;
constexpr uint32_t layer_binary[]={
#include "gb203_layers.inc"
};
constexpr unsigned layer_code=rainbow_code+0x4000,layer_rects=0x9000;
static_assert(sizeof(layer_binary)==8192 && 0x4000+sizeof(layer_binary)<=0x8000 &&
              sizeof(rainbow_binary)<=0x4000 && vram::va+rainbow_code+layer_rects==0x200149000ULL &&
              vram::va+vram::layer_va(0)==0x210000000ULL && vram::va+vram::back==0x208000000ULL);
constexpr uint64_t rainbow_signal(unsigned n) { return 0x50c0000150c00001ULL+n; }
static_assert(sizeof(rainbow_binary)==10496 && sizeof(rainbow_binary)<vram::span);
static_assert(vram::va+vram::composed+4*vram::margin==0x206008000ULL);
constexpr unsigned motion_code=0x7000, motion_release=0xb000, ce_release=0xd000;
constexpr unsigned motion_desc(unsigned i) { return 4*vram::span+i*2048; }
constexpr uint64_t motion_signal(unsigned i) { return 0x509d0001509d0001ULL+i; }
static_assert(motion_code+sizeof(motion_binary)<=channel::marker);
static_assert(sizeof(motion_binary)==1024 && motion_release+16*vram::frames<ce_release);
static_assert(sizeof(gradient_binary)==896 && vram::va+vram::screen+vram::margin*4==0x200208000ULL);
constexpr unsigned expected(unsigned i) { return 0x50800000u+i*0x10101u; }
// NVCEC0 QMD V05_00, 384 bytes. One warp per CTA, one release per grid.
struct Qmd {
    uint32_t words[96]{};
    void field(unsigned first,uint64_t v) {
        words[first/32]|=uint32_t(v<<(first%32));
        words[first/32+1]|=uint32_t(v>>(32-first%32));
    }
    void build(bool gradient=false,unsigned i=vram::frames,unsigned sequence=UINT32_MAX,bool layered=false) {
        const bool rainbow=sequence!=UINT32_MAX;
        const bool motion=i<vram::frames;
        const auto program=vram::va+(layered ? layer_code : rainbow ? rainbow_code : motion ? motion_code : gradient ? gradient_code : code);
        field(144,63); field(151,2); // group, GRID_CTA
        field(288,1); field(289,2); field(291,1); // two-word release, system barrier
        field(300,1); // RELEASE_PAYLOAD64B is independent of structure size
        field(448,0xc0); field(456,1); field(457,1); field(468,5);
        field(472,0x3f); // texture, instruction and data cache invalidation
        field(480,vram::va+(motion ? motion_release+16*i : gradient ? gradient_release : release));
        field(544,rainbow ? rainbow_signal(sequence) : motion ? motion_signal(i) : gradient ? gradient_signal : signal); field(624,1);
        field(1024,program>>4);
        field(1077,(layered ? (sizeof(layer_binary)+255) : rainbow ? (sizeof(rainbow_binary)+255) : motion ? sizeof(motion_binary) : gradient ? sizeof(gradient_binary) : sizeof(binary))>>8);
        field(1088,32); field(1104,1); field(1120,1); field(1128,layered ? 34 : rainbow ? 38 : gradient ? 14 : 10);
        field(1137,1); field(1152,8); field(1163,9); field(1169,26); field(1175,9);
        field(1200,0x240/16);
        field(1248,gradient ? 80 : 1); field(1280,gradient ? 1440 : 1); field(1312,1);
        field(1344,(vram::va+(motion ? motion_desc(i)+1024 : constant))>>6);
        field(1395,rainbow ? 60 : motion ? 57 : 56);
        field(1856,1); field(1859,1); field(1888,program>>8);
    }
};
// Immutable, 2 KiB per dispatch. New QMD, parameter buffer and completion
// address each time, so no CPU updates race a GPU prefetch.
template<class Window,class IO>
static bool stage_motion(Window& w,IO& io,uint64_t root) {
    for (unsigned j=0;j<vram::param_pages;++j) {
        auto* p=w.page(vram::params(root)+j*vram::span);
        if (!p || io.expired()) return false;
        for (unsigned n=0;n<32;++n) {
            const unsigned i=j*32+n;
            Qmd q{};
            q.build(true,i);
            auto* dest=p+512*n;
            auto word=[&](unsigned k)->uint32_t {
                if (k<96) return q.words[k];
                if (k==256+189) return 0x7294;
                if (k==256+191) return 0x7293;
                if (k==256+223) return 0xfffdc0;
                if (k==256+224) return i+1;
                return 0;
            };
            for (unsigned k=0;k<512;++k) dest[k]=word(k);
            __asm__ volatile("mfence" ::: "memory");
            for (unsigned k=0;k<512;++k) if (dest[k]!=word(k)) return false;
        }
    }
    return true;
}
static uint32_t image(unsigned i,const Qmd& q,const Qmd& frame) {
    if (i>=motion_code/4 && i<(motion_code+sizeof(motion_binary))/4) return motion_binary[i-motion_code/4];
    if (i>=motion_release/4-1 && i<motion_release/4+4*vram::frames && (i&3)>=2) return guard;
    if (i>=gradient_code/4 && i<(gradient_code+sizeof(gradient_binary))/4)
        return gradient_binary[i-gradient_code/4];
    if (i>=gradient_qmd/4 && i<(gradient_qmd+sizeof(frame))/4) return frame.words[i-gradient_qmd/4];
    if (i==gradient_release/4-1 || i==gradient_release/4+2) return guard;
    if (i>=code/4 && i<(code+sizeof(binary))/4) return binary[i-code/4];
    if (i>=descriptor/4 && i<(descriptor+sizeof(q))/4) return q.words[i-descriptor/4];
    if (i==constant/4+189) return 0x7294;
    if (i==constant/4+191) return 0x7293;
    if (i==constant/4+223) return 0xfffdc0;
    if ((i>=result/4-16 && i<result/4+48) || i==release/4-1 || i==release/4+2) return guard;
    return 0;
}
template<class IO>
static bool output(const volatile uint32_t* p,IO& io) {
    if (!p) return false;
    const uint32_t low=p[release/4], high=p[release/4+1];
    uint32_t lanes=0, guards=0, first=0, last=0;
    for (unsigned i=0;i<32;++i) {
        const uint32_t value=p[result/4+i];
        if (i==0) first=value;
        if (i==31) last=value;
        if (value!=expected(i)) lanes|=1u<<i;
        if (p[result/4-16+i+(i<16 ? 0 : 32)]!=guard) guards|=1u<<i;
    }
    unsigned edges=0;
    if (p[release/4-1]!=guard) edges|=1;
    if (p[release/4+2]!=guard) edges|=2;
    io.progress("9B.1 QMD release low:",low);
    io.progress("9B.1 QMD release high:",high);
    io.progress("9B.1 lane zero:",first);
    io.progress("9B.1 lane 31:",last);
    io.progress("9B.1 lane mismatch mask:",lanes);
    io.progress("9B.1 output guard mismatch mask:",guards);
    io.progress("9B.1 release guard mismatch mask:",edges);
    return low==uint32_t(signal) && high==uint32_t(signal>>32) && !(lanes|guards|edges);
}
static channel::Packet dispatch(bool gradient,unsigned i=vram::frames) {
    channel::Packet p{};
    auto push=[&](unsigned address,unsigned n) { p.emit(0x20002000|(n<<16)|(address>>2)); };
    push(0,1); p.emit(0xcec0);
    push(0x7b0,2); p.emit(0x7293); p.emit(0);
    push(0x2a0,2); p.emit(0x7294); p.emit(0);
    push(0x790,2); p.emit(local>>32); p.emit(uint32_t(local));
    push(0x2e4,3); p.emit(0); p.emit(0x200000); p.emit(0xff);
    push(0x2b4,1); p.emit((vram::va+(i<vram::frames ? motion_desc(i) : gradient ? gradient_qmd : descriptor))>>8);
    push(0x2c0,1); p.emit(9); // SEND_SIGNALING_PCAS2_B, prefetch and schedule
    return p;
}

// This session only follows the firmware mode. Keep the exact armed
// registers so every later check detects a layout change.
struct Raster {
    unsigned total=0x05dc0aa0,end=0x0033006f,start=0x05d30a6f,period=5000;
    constexpr unsigned lines() const { return total>>16; }
    constexpr unsigned blank_start() const { return start>>16; }
    constexpr unsigned blank_end() const { return end>>16; }
    constexpr bool valid() const {
        const unsigned ht=total&65535,hs=start&65535,he=end&65535;
        return lines()>1440 && lines()<=8192 && ht>2560 && ht<=16384 &&
               blank_start()<lines() && blank_start()==blank_end()+1440 &&
               hs<ht && hs==he+2560;
    }
    constexpr bool bands() const {
        return total==0x05dc0aa0 && end==0x0033006f && start==0x05d30a6f &&
               period>=4950 && period<=5050;
    }
    template<class Read> bool matches(Read read) const {
        return read(0x68a064)==total && read(0x68a06c)==end && read(0x68a070)==start;
    }
};
static Raster armed{};
// Read the armed GB20x head state. As in Nouveau, read V before H
// to release the horizontal latch. Do not touch interrupt masks or modes.
template<class Bar,class IO>
static unsigned timing(Bar& bar,IO& io,Raster* measured=nullptr) {
    io.checkpoint("9 display: sampling armed timings, no mode or IRQ writes");
    const auto rate=io.cycles_per_ms();
    if (rate<1000 || rate>100000000) return 0;
    for (unsigned head=0;head<4;++head) {
        const unsigned off=head*0x800;
        const auto total=bar(0x68a064+off),end=bar(0x68a06c+off),start=bar(0x68a070+off);
        if (total && total!=UINT32_MAX) {
            io.progress("9 display armed head:",head);
            io.progress("9 display totals V:H:",total);
            io.progress("9 display blank start V:H:",start);
            io.progress("9 display blank end V:H:",end);
        }
        Raster candidate{total,end,start,0};
        const unsigned vt=total>>16,ht=total&65535;
        if (!candidate.valid()) continue;
        io.progress("9 display candidate head:",head);
        const auto begin=io.cycles();
        display_pacing::Samples samples{};
        unsigned prev=0,wraps=0,changes=0;
        for (unsigned i=0;i<200000 && io.cycles()-begin<rate*100 && !io.expired();++i) {
            const unsigned y=bar(0x616330+off)&65535,x=bar(0x616334+off)&65535;
            if (y>=vt || x>=ht) { wraps=0; break; }
            if (i && y!=prev) ++changes;
            if (prev>y+vt/2) {
                if (!samples.add(io.cycles(),rate)) return 0;
                if (++wraps>=5) break;
            }
            prev=y;
        }
        io.progress("9 display line changes:",changes);
        io.progress("9 display raster wraps:",wraps);
        if (wraps==5 && samples.period() && changes>=100 && head==0 &&
            candidate.matches([&](unsigned reg){return bar(reg);})) {
            const auto us=samples.period();
            candidate.period=us;
            if (measured) *measured=candidate;
            io.progress("9 display measured period us:",us);
            io.progress("14A measured refresh Hz:",display_pacing::hz(us));
            io.progress("14A period spread us:",samples.high-samples.low);
            io.progress("9 display estimated blank us:",us*(vt-1440)/vt);
            io.checkpoint("9 display raster observed, no flip attempted");
            return us;
        }
        return 0;
    }
    io.checkpoint("9 display no verified moving raster for this mode");
    return 0;
}
}
