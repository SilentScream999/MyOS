#pragma once
#include <stdint.h>

// TPM2_GetCapability(TPM_CAP_PCRS). No session, values or key material.
namespace tpm_capability {
constexpr uint8_t request[]={0x80,1,0,0,0,22,0,0,1,0x7a,0,0,0,5,0,0,0,0,0,0,0,1};
constexpr unsigned limit=512;
inline uint32_t be32(const uint8_t* p){
    return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];
}
// Match EFI_TCG2_EVENT_ALGORITHM_BITMAP for comparison with firmware.
// Unknown algorithms are reported separately from the five standard bits.
// Inventory and read-only selection only. Allocation does not prove a
// trustworthy event log or authorize unsealing a credential.
constexpr uint8_t boot_mask=0x91; // PCRs 0, 4 and 7
enum class Bank : uint8_t { none=0, sha1=4, sha256=11 };
struct Banks {
    uint32_t listed=0,active=0,boot=0;
    Bank select()const{
        if(boot&2)return Bank::sha256;
        if(boot&1)return Bank::sha1;
        return Bank::none;
    }
};
inline uint32_t bank_flag(unsigned algorithm){
    switch(algorithm){
        case 0x04:return 1;  // SHA-1
        case 0x0b:return 2;  // SHA-256
        case 0x0c:return 4;  // SHA-384
        case 0x0d:return 8;  // SHA-512
        case 0x12:return 16; // SM3-256
        default:return 0x80000000u;
    }
}
inline const char* parse(const uint8_t* p,unsigned capacity,Banks* result=nullptr){
    if(result)*result={};
    if(!p||capacity<10||p[0]!=0x80||p[1]!=1)return "invalid reply header";
    unsigned len=be32(p+2);
    if(len<10||len>capacity||len>limit)return "invalid reply length";
    if(be32(p+6))return "TPM returned an error";
    if(len<19||p[10]||be32(p+11)!=5)return "incomplete PCR capabilities";
    unsigned count=be32(p+15),offset=19;
    if(!count||count>64)return "invalid bank count";
    Banks banks;
    for(unsigned i=0;i<count;++i){
        if(len-offset<3)return "short bank descriptor";
        unsigned alg=p[offset]*256+p[offset+1],bytes=p[offset+2];offset+=3;
        if(!bytes||bytes>4||bytes>len-offset)return "invalid bank mask";
        unsigned flag=bank_flag(alg);
        if((flag&3)&&(banks.listed&flag))return "duplicate PCR bank";
        banks.listed|=flag;
        if((p[offset]&boot_mask)==boot_mask)banks.boot|=flag;
        for(unsigned j=0;j<bytes;++j)if(p[offset+j])banks.active|=flag;
        offset+=bytes;
    }
    if(offset!=len)return "unexpected bank data";
    if(result)*result=banks;
    if(banks.select()==Bank::sha256)return "passed, SHA-256 bank active";
    if(banks.select()==Bank::sha1)return "passed, SHA-1 compatibility bank active";
    return "passed, no compatible boot PCR bank";
}
// TPM2_PCR_Read, one selection. Never try another algorithm after a read error.
struct Read {
    uint8_t data[20]={0x80,1,0,0,0,20,0,0,1,0x7e,0,0,0,1,0,0,3,boot_mask,0,0};
    explicit Read(Bank bank){data[15]=uint8_t(bank);}
    bool valid(const uint8_t* p,unsigned capacity)const{
        unsigned size=data[15]==11?32:data[15]==4?20:0;
        unsigned len=28+3*(2+size);
        if(!size||!p||capacity<len||p[0]!=128||p[1]!=1||be32(p+2)!=len||
           be32(p+6)||be32(p+14)!=1||be32(p+24)!=3)return false;
        for(unsigned i=0;i<6;++i)if(p[18+i]!=data[14+i])return false;
        for(unsigned i=28;i<len;i+=size+2)if(p[i]||p[i+1]!=size)return false;
        return true;
    }
};
inline const char* read_status(Bank bank){
    return bank==Bank::sha256?"passed, SHA-256 PCRs 0/4/7 readable":
           bank==Bank::sha1?"passed, SHA-1 compatibility PCRs 0/4/7 readable":"no PCR bank selected";
}
struct Region {
    uint64_t start,size;
    bool contains(uint64_t p,unsigned n)const{
        return start&&n&&p>=start&&size>=n&&p-start<=size-n;
    }
};
template<class IO> const char* transfer(IO& io,uint64_t base,const uint8_t* command,
                                      unsigned n,uint8_t (&reply)[limit]){
    if((base&3)||!io.allowed(base,48))return "control area outside resources";
    auto* regs=(volatile uint32_t*)io.map(base,48);
    if(!regs)return "control map failed";
    if(regs[1]&1||regs[2]||regs[3])return "controller busy or failed";
    uint64_t cmd=regs[7]|uint64_t(regs[8])<<32,rsp=regs[10]|uint64_t(regs[11])<<32;
    unsigned size=regs[9]<limit?regs[9]:limit;
    if(regs[6]<n||size<19||!io.allowed(cmd,n)||!io.allowed(rsp,size))
        return "buffer outside resources";
    if((cmd<base+48&&base<cmd+n)||(rsp<base+48&&base<rsp+size)||
       (cmd!=rsp&&cmd<rsp+size&&rsp<cmd+n))return "buffer overlap";
    auto* out=(volatile uint8_t*)io.map(cmd,n);
    auto* in=(volatile uint8_t*)io.map(rsp,size);
    if(!out||!in)return "buffer map failed";
    if(regs[3]||regs[2])return "controller busy";
    for(unsigned i=0;i<n;++i)out[i]=command[i];
    asm volatile("mfence":::"memory");
    if(!io.start(regs))return "ACPI start failed";
    if(!io.wait(regs))return "completion timeout";
    if(regs[1]&1)return "device error";
    for(unsigned i=0;i<10;++i)reply[i]=in[i];
    unsigned length=be32(reply+2);
    if(length>size)return "invalid reply length";
    for(unsigned i=10;i<length;++i)reply[i]=in[i];
    return nullptr;
}
template<class IO> const char* query(IO& io,uint64_t base){
    uint8_t reply[limit]{};
    if(auto error=transfer(io,base,request,sizeof(request),reply))return error;
    Banks banks;
    auto status=parse(reply,limit,&banks);
    auto bank=banks.select();
    if(bank==Bank::none)return status;
    Read read(bank);
    if(auto error=transfer(io,base,read.data,sizeof(read.data),reply))return error;
    return read.valid(reply,limit)?read_status(bank):"invalid PCR read response";
}
}
