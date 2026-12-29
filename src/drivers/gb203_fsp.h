#pragma once
#include "gb203_boot.h"

namespace nvidia::fsp {
// GB20x uses the v2 CoT payload on the GH100 FSP transport. Bytes are
// little-endian, including the 64-bit FMC and boot-parameter addresses.
// See nouveau nvkm/subdev/fsp/{gb202,gh100}.c and nvkm/falcon/gp102.c.
struct Packet {
    uint32_t words[217];
};
static_assert(sizeof(Packet)==868);

static bool build(Packet& p,const fw::BootMap& map,const fw::Layout& l) {
    if (!map.valid() || l.hash.size!=48 || l.key.size!=97 || l.signature.size!=96 ||
        !l.hash.p || !l.key.p || !l.signature.p || l.fmc.size!=0x30a48) return false;
    p={};
    p.words[0]=0xc0000000;
    p.words[1]=0x1410de7e;
    p.words[2]=(860u<<16)|2;
    p.words[3]=uint32_t(map.fmc.base);
    p.words[4]=uint32_t(map.fmc.base>>32);
    p.words[8]=fw::fsp_reserve;
    p.words[10]=0x100000;
    auto copy=[&](unsigned offset,fw::Blob blob) {
        auto* data=reinterpret_cast<uint8_t*>(&p);
        for (unsigned i=0;i<blob.size;++i) data[offset+i]=blob.p[i];
    };
    copy(44,l.hash);
    copy(92,l.key);
    copy(476,l.signature);
    const uint64_t args=map.block.base+offsetof(fw::BootBlock,fmc);
    p.words[215]=uint32_t(args);
    p.words[216]=uint32_t(args>>32);
    return true;
}

constexpr unsigned tx_head=0x8f2c00,tx_tail=0x8f2c04,rx_head=0x8f2c80,rx_tail=0x8f2c84;
constexpr unsigned port=0x8f2ac0,data=0x8f2ac4;
constexpr unsigned mail0=0x110040,mail1=0x110044,hwcfg=0x1100f4,cpu=0x111388;
static bool invalid(uint32_t v) { return v==UINT32_MAX || (v>>20)==0xbad; }
static bool locked(uint32_t v) { return (v&0xffffff00u)==0xbadf4100u; }
enum class Result {
    not_ready, master_failed, reply_timeout, reply_size, reply_header,
    rejected, mailbox_error, startup_timeout, read_error, active
};
struct Report {
    Result result=Result::not_ready;
    bool submitted=false,restored=false;
    uint32_t reply[5]{},mb0=0,mb1=0,hw=0,control=0;
};

template<class IO>
static Result exchange(IO& io,const Packet& p,Report& report) {
    // EMEM port zero, autoincrement on write. TAIL names the final word.
    io.write(port,1u<<24);
    for (uint32_t word:p.words) io.write(data,word);
    report.submitted=true;
    io.write(tx_tail,sizeof(Packet)-4);
    io.write(tx_head,0);
    io.checkpoint("NVIDIA 8D FSP request posted");
    for (unsigned i=0;;++i) {
        const auto head=io.read(rx_head),tail=io.read(rx_tail);
        if (invalid(head)||invalid(tail)) return Result::read_error;
        if (head!=tail) {
            if (head || tail!=sizeof(report.reply)-4) return Result::reply_size;
            break;
        }
        if (i==1000 || io.expired()) return Result::reply_timeout;
        io.delay();
    }
    io.write(port,1u<<25);
    for (auto& word:report.reply) word=io.read(data);
    io.progress("FSP reply type:",report.reply[1]);
    io.progress("FSP reply error:",report.reply[4]);
    io.write(rx_tail,0);
    io.write(rx_head,0);
    const auto* reply=report.reply;
    if ((reply[0]&0xc0000000)!=0xc0000000 || (reply[1]&0xffffff7f)!=0x1510de7e ||
        reply[3]!=0x14) return Result::reply_header;
    if (reply[4]) return Result::rejected;
    io.checkpoint("NVIDIA 8D FSP accepted request");

    // The GSP may publish the boot argument address temporarily. Once the
    // target opens, require an empty mailbox, lockdown release and active CPU.
    for (unsigned i=0;i<2000 && !io.expired();++i) {
        report.mb0=io.read(mail0);
        if (!locked(report.mb0)) {
            if (invalid(report.mb0)) return Result::read_error;
            if (report.mb0) {
                report.mb1=io.read(mail1);
                if (report.mb0!=p.words[215] || report.mb1!=p.words[216])
                    return Result::mailbox_error;
            } else {
                report.hw=io.read(hwcfg);
                if (invalid(report.hw) && !locked(report.hw)) return Result::read_error;
                if (report.hw && !locked(report.hw) && !(report.hw&(1u<<13))) {
                    report.control=io.read(cpu);
                    if (invalid(report.control)) return Result::read_error;
                    if ((report.control&0x90)==0x80) return Result::active;
                }
            }
        }
        io.delay();
    }
    return Result::startup_timeout;
}

template<class IO>
static bool ready(IO& io,uint16_t old) {
    return old!=0xffff && (old&6)==2 && io.read(0xad00bc)==0xff &&
        locked(io.read(hwcfg)) && !io.read(tx_head) && !io.read(tx_tail) &&
        !io.read(rx_head) && !io.read(rx_tail);
}

// Single attempt. The caller pins the buffers before enabling bus mastering
// and never frees them after submission. No reset or retry on a live display.
template<class IO,class OnActive>
static Report run(IO& io,const Packet& p,OnActive on_active) {
    Report report{};
    const uint16_t old=io.command();
    if (!ready(io,old)) return report;
    io.checkpoint("NVIDIA 8D enabling PCI bus master");
    io.command(old|4);
    if (io.command()!=uint16_t(old|4)) report.result=Result::master_failed;
    else {
        io.checkpoint("PCI bus mastering confirmed, writing FSP request");
        report.result=exchange(io,p,report);
    }
    if (report.result==Result::active) on_active();
    io.checkpoint("Restoring PCI command");
    io.command(old);
    report.restored=io.command()==old;
    io.checkpoint(report.restored ? "PCI restore verified" : "PCI restore failed");
    return report;
}
template<class IO>
static Report run(IO& io,const Packet& p) { return run(io,p,[]{}); }
}
