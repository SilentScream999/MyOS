// Standalone x64 UEFI diagnostic. Uses the firmware TCG2 transport before
// ExitBootServices. No filesystem access, variable writes or TPM provisioning.
#include <stddef.h>
#include <stdint.h>
#include "src/arch/tpm_capability.h"
#include "src/arch/tpm_handoff.h"
#include "src/arch/tpm_replay.h"
#include "src/arch/wifi_tpm_key.h"
extern "C" int mbedtls_sha1(const uint8_t*,size_t,uint8_t*);
extern "C" int mbedtls_sha256(const uint8_t*,size_t,uint8_t*,int);
extern "C" void* memcpy(void* d,const void* s,size_t n){
    for(size_t i=0;i<n;++i)((volatile uint8_t*)d)[i]=((const uint8_t*)s)[i];
    return d;
}
extern "C" void* memset(void* d,int v,size_t n){
    for(size_t i=0;i<n;++i)((volatile uint8_t*)d)[i]=v;
    return d;
}
extern "C" void mbedtls_platform_zeroize(void* d,size_t n){memset(d,0,n);}

namespace {
using Status=uint64_t;
using tpm_handoff::Guid;
struct Key {uint16_t scan,character;};
struct Input {void* reset;Status (*read)(Input*,Key*);void* event;};
struct Output {void* reset;Status (*text)(Output*,const char16_t*);};
struct Capability {
    uint8_t size,major,minor,protocol_major,protocol_minor;
    uint32_t supported,logs;
    uint8_t present;
    uint16_t max_command,max_response;
    uint32_t manufacturer,count,active;
};
static_assert(offsetof(Capability,supported)==8&&offsetof(Capability,active)==32&&sizeof(Capability)==36);
struct Tcg2 {
    Status (*capability)(Tcg2*,Capability*);
    Status (*log)(Tcg2*,uint32_t,uint64_t*,uint64_t*,uint8_t*);
    void *extend;
    Status (*submit)(Tcg2*,uint32_t,uint8_t*,uint32_t,uint8_t*);
    Status (*active_banks)(Tcg2*,uint32_t*);
    void* set_banks; // Presence only. Never call the bank-change operation.
    Status (*last_change)(Tcg2*,uint32_t*,uint32_t*);
};
static_assert(offsetof(Tcg2,active_banks)==32&&offsetof(Tcg2,last_change)==48);
// UEFI 2.x table prefixes, with unused function pointers skipped.
struct Boot {
    uint8_t header[24];
    void* before_map[4];
    Status (*map)(uint64_t*,void*,uint64_t*,uint64_t*,uint32_t*);
    Status (*pool)(uint32_t,uint64_t,void**);
    Status (*release)(void*);
    void* events[2];
    Status (*wait)(uint64_t,void**,uint64_t*);
    void* before_handle[6];
    Status (*handle)(void*,Guid*,void**);
    void* before_table[4];
    Status (*install)(Guid*,void*);
    Status (*load)(uint8_t,void*,void*,void*,uint64_t,void**);
    Status (*start)(void*,uint64_t*,void**);
    void* before_locate[13];
    Status (*locate)(Guid*,void*,void**);
};
struct Runtime {
    uint8_t header[24];
    void* time_services[6];
    Status (*get)(const char16_t*,Guid*,uint32_t*,uint64_t*,void*);
};
struct System {
    uint8_t header[24];
    void* vendor;
    uint32_t revision;
    void* input_handle;
    Input* input;
    void* output_handle;
    Output* output;
    void *error_handle,*error;
    Runtime* runtime;
    Boot* boot;
};
static_assert(offsetof(System,boot)==96&&offsetof(Boot,locate)==320);
static_assert(offsetof(Runtime,get)==72&&offsetof(Tcg2,submit)==24);

tpm_handoff::Secure secure_boot(Runtime* rt){
    Guid global{0x8be4df61,0x93ca,0x11d2,{0xaa,0x0d,0,0xe0,0x98,3,0x2b,0x8c}};
    uint64_t n=1;
    uint8_t active=0;
    if(!rt||!rt->get||rt->get(u"SecureBoot",&global,nullptr,&n,&active)||n!=1||active>1)
        return tpm_handoff::unknown;
    return active?tpm_handoff::enabled:tpm_handoff::disabled;
}
static tpm_handoff::Replay replay(Boot* b,Tcg2* t,uint32_t formats,unsigned alg,const uint8_t* expected){
    using namespace tpm_handoff;
    unsigned format=(formats&2)?2:(alg==4?formats&1:0);
    uint64_t first=0,last=0;
    uint8_t cut=0;
    if(!format||!t->log||t->log(t,format,&first,&last,&cut)||!first)return unchecked;
    if(cut)return truncated;
    if(last<=first||last-first>=0x400000)return malformed;
    // GetEventLog supplies the final record's start. Bound that record
    // by the containing firmware allocation and a hard maximum.
    static uint64_t descriptors[8192];
    uint64_t bytes=sizeof(descriptors),key=0,stride=0;
    uint32_t version=0;
    if(b->map(&bytes,descriptors,&key,&stride,&version)||bytes>sizeof(descriptors)||
       stride<40||stride%8||bytes%stride)return unchecked;
    for(unsigned i=0;i<bytes;i+=stride){
        auto d=descriptors+i/8;
        if(first<d[1]||d[3]>0x100000000ULL||last-d[1]>=d[3]*4096)continue;
        uint64_t len=d[3]*4096-(first-d[1]);
        if(len>0x400000)len=0x400000;
        return tpm_replay::verify({(const uint8_t*)first,(unsigned)len},last-first,format==1,
            alg,expected,[alg](const uint8_t* data,unsigned n,uint8_t* out){
                return !(alg==4?mbedtls_sha1(data,n,out):mbedtls_sha256(data,n,out,0));
            });
    }
    return malformed;
}
struct Report {
    uint8_t pcr4[32]{};
    tpm_handoff::Replay replay_state=tpm_handoff::unchecked;
    tpm_handoff::Result result=tpm_handoff::unavailable;
    tpm_capability::Banks banks{};
    Capability firmware{};
    bool has_firmware=false,has_active=false;
    uint32_t active=0;
    const char* change="unknown";
    const char* prior="unavailable";
    const char* selection="unavailable";
};
const char* check(Boot* boot,Report& report,tpm_handoff::Record* vault=nullptr,const Report* before=nullptr,bool snapshot=false){
    Guid protocol{0x607f766c,0x7455,0x42be,{0x93,0x0b,0xe4,0xd7,0x6d,0xb2,0x72,0x0f}};
    void* interface=nullptr;
    if(boot->locate(&protocol,nullptr,&interface)||!interface)return "TCG2 protocol unavailable";
    auto* tpm=static_cast<Tcg2*>(interface);
    report.result=tpm_handoff::failed;
    auto& fw=report.firmware;
    fw.size=sizeof(fw);
    report.has_firmware=tpm->capability&&!tpm->capability(tpm,&fw)&&
        fw.major==1&&fw.minor>=1&&fw.size>=sizeof(fw)&&fw.present;
    // Older TCG2 tables can end at SubmitCommand.
    if(report.has_firmware&&fw.protocol_major==1&&fw.protocol_minor>=1){
        report.has_active=tpm->active_banks&&!tpm->active_banks(tpm,&report.active);
        report.change=tpm->set_banks?"present (untested)":"absent";
        uint32_t present=0,response=0;
        if(tpm->last_change&&!tpm->last_change(tpm,&present,&response))
            report.prior=!present?"none":response?"nonzero response":"success";
    }
    using namespace tpm_capability;
    uint8_t command[sizeof(request)],reply[limit];
    for(unsigned i=0;i<sizeof(request);++i)command[i]=request[i];
    for(auto& b:reply)*(volatile uint8_t*)&b=0;
    if(!tpm->submit||tpm->submit(tpm,sizeof(command),command,sizeof(reply),reply))
        return "TCG2 request failed";
    auto status=parse(reply,sizeof(reply),&report.banks);
    auto bank=report.banks.select();
    if(bank==Bank::none)return status;
    if(!report.has_active||((fw.active^report.banks.active)&3)||
       ((report.active^fw.active)&3)||(fw.active&~fw.supported&3)){
        report.selection="UEFI bank state unconfirmed";
        return status;
    }
    Read read(bank);
    for(auto& b:reply)*(volatile uint8_t*)&b=0;
    if(tpm->submit(tpm,sizeof(read.data),read.data,sizeof(reply),reply))
        report.selection="PCR read failed";
    else if(!read.valid(reply,sizeof(reply)))report.selection="invalid PCR read response";
    else{
        report.selection=read_status(bank);
        report.result=bank==Bank::sha256?tpm_handoff::sha256:tpm_handoff::sha1;
        unsigned width=bank==Bank::sha256?32:20;
        memcpy(report.pcr4,reply+32+width,width);
        // Don't snapshot the UEFI event log before LoadImage. On some
        // firmware the first GetEventLog freezes the returned log.
        if(snapshot)return status;
        report.replay_state=replay(boot,tpm,fw.logs,unsigned(bank),reply+30);
#ifdef WYZAR_PROFILES
        if(vault&&report.replay_state==tpm_handoff::matched){
            vault->key_error=1;
            if(!before||before->result!=report.result||
               tpm_replay::equal(before->pcr4,report.pcr4,width))return status;
            vault->key_error=2;
            uint8_t random[]={128,1,0,0,0,12,0,0,1,0x7b,0,32};
            if(!tpm->submit(tpm,sizeof(random),random,sizeof(reply),reply)&&be32(reply+2)==44&&
               !be32(reply+6)&&!reply[10]&&reply[11]==32){
                vault->has_key=wifi_tpm::derive([&](auto q,unsigned n,auto r,unsigned cap){
                    return !tpm->submit(tpm,n,q,cap,r);
                },unsigned(bank),reply+12,vault->key,&vault->key_error);
                if(vault->has_key)vault->key_error=0;
            }
        }
#endif
    }
    return status;
}
void print(Output* out,const char* line){
    char16_t buf[128];
    unsigned i=0;
    while(line[i]&&i<127){buf[i]=line[i];++i;}
    buf[i]=0;
    out->text(out,buf);
}
void list(Output* out,const char* title,uint32_t bits){
    print(out,title);
    if(!bits)print(out," none");
    if(bits&1)print(out," SHA-1");
    if(bits&2)print(out," SHA-256");
    if(bits&4)print(out," SHA-384");
    if(bits&8)print(out," SHA-512");
    if(bits&16)print(out," SM3-256");
    if(bits&~31u)print(out," other");
}
}
#ifdef WYZAR_USB_STAGE
// Append a file path to the same partition's device path. Let firmware
// load and authenticate the child according to its normal image policy.
struct Loaded {uint32_t revision;void *parent,*system,*device;};
static_assert(offsetof(Loaded,device)==24&&offsetof(Boot,load)==200);
static Status load_child(void* image,Boot* b,void** child){
    Guid loaded{0x5b1b31a1,0x9562,0x11d2,{0x8e,0x3f,0,0xa0,0xc9,0x69,0x72,0x3b}};
    Guid path{0x09576e91,0x6d3f,0x11d2,{0x8e,0x39,0,0xa0,0xc9,0x69,0x72,0x3b}};
    void *info=nullptr,*raw=nullptr;
    constexpr Status invalid=(1ull<<63)|2;
    if(b->handle(image,&loaded,&info)||!info||
       b->handle(((Loaded*)info)->device,&path,&raw)||!raw)return invalid;
    auto* src=(uint8_t*)raw;
    unsigned n=0;
    while(n<=4092){
        unsigned len=src[n+2]+256u*src[n+3];
        if(len<4||len>4096-n)return invalid;
        if(src[n]==127){
            if(src[n+1]!=255||len!=4)return invalid;
            break;
        }
        n+=len;
    }
    if(n>4092)return invalid;
    constexpr char16_t file[]=u"\\EFI\\BOOT\\LIMINE.EFI";
    constexpr unsigned size=4+sizeof(file);
    void* buffer=nullptr;
    auto rc=b->pool(2,n+size+4,&buffer);
    if(rc)return rc;
    auto* dst=(uint8_t*)buffer;
    for(unsigned i=0;i<n;++i)dst[i]=src[i];
    dst[n]=4;dst[n+1]=4;dst[n+2]=size;dst[n+3]=0;
    for(unsigned i=0;i<sizeof(file);++i)dst[n+4+i]=((const uint8_t*)file)[i];
    for(unsigned i=0;i<4;++i)dst[n+size+i]=src[n+i];
    rc=b->load(0,image,buffer,nullptr,0,child);
    b->release(buffer);
    return rc;
}
extern "C" Status efi_main(void* image,System* system){
    auto* b=system->boot;
    Report before;
#ifdef WYZAR_PROFILES
    check(b,before,nullptr,nullptr,true);
#endif
    void* child=nullptr;
    auto rc=load_child(image,b,&child);
    if(rc){
        print(system->output,"WyzarOS: firmware refused or failed to load LIMINE.EFI\r\n");
        return rc;
    }
    Report report;
    tpm_handoff::Record record;
    check(b,report,&record,&before);
    auto key=tpm_handoff::id;
    void* data=nullptr;
    bool installed=false;
    if(!b->pool(6,sizeof(tpm_handoff::Record),&data)){ // EfiRuntimeServicesData
        record.result=report.result;
        record.replay=report.replay_state;
        record.secure=secure_boot(system->runtime);
        *(tpm_handoff::Record*)data=record;
        installed=!b->install(&key,data);
        if(!installed){wifi_tpm::wipe(data,sizeof(record));b->release(data);}
    }
    wifi_tpm::wipe(&record,sizeof(record));
    rc=b->start(child,nullptr,nullptr);
    if(installed){
        wifi_tpm::wipe(data,sizeof(record));
        if(!b->install(&key,nullptr))b->release(data);
    }
    if(rc)print(system->output,"WyzarOS: could not start EFI/BOOT/LIMINE.EFI\r\n");
    return rc;
}
#else
extern "C" Status efi_main(void*,System* system){
    if(!system||!system->boot||!system->output)return 1ull<<63|2;
    auto* out=system->output;
    print(out,"\r\nWyzarOS   /   Firmware check\r\n\r\nSecure Boot: ");
    print(out,tpm_handoff::secure_name(secure_boot(system->runtime)));
    print(out,"\r\nTPM2 capabilities: ");
    Report report;
    print(out,check(system->boot,report));
    if(report.banks.listed){
        list(out,"\r\nTPM listed:",report.banks.listed);
        list(out,"\r\nTPM active:",report.banks.active);
    }
    if(report.has_firmware){
        list(out,"\r\nUEFI supported:",report.firmware.supported);
        list(out,"\r\nUEFI active:",report.firmware.active);
        if(report.has_active)list(out,"\r\nDirect bank query:",report.active);
        else print(out,"\r\nDirect bank query: unavailable");
        print(out,"\r\nBank change interface: ");print(out,report.change);
        print(out,"\r\nPrevious bank request: ");print(out,report.prior);
        print(out,"\r\nBoot PCR check: ");print(out,report.selection);
        print(out,"\r\nEvent log: ");print(out,tpm_handoff::replay_name(report.replay_state));
        print(out,"\r\nRead-only check. No bank change requested.");
    }else print(out,"\r\nUEFI bank list unavailable");
    print(out,"\r\n\r\nCheck complete. Press a key to return to firmware.\r\n");
    if(system->input&&system->input->event){
        uint64_t which;
        Key key;
        if(!system->boot->wait(1,&system->input->event,&which))
            system->input->read(system->input,&key);
    }
    return 0;
}
#endif
