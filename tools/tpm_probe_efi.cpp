// Standalone x64 UEFI diagnostic. Uses the firmware TCG2 transport before
// ExitBootServices. No filesystem access, variable writes or TPM provisioning.
#include <stddef.h>
#include <stdint.h>
#include "src/arch/tpm_capability.h"

namespace {
using Status=uint64_t;
struct Guid {uint32_t a;uint16_t b,c;uint8_t d[8];};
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
    void *log,*extend;
    Status (*submit)(Tcg2*,uint32_t,uint8_t*,uint32_t,uint8_t*);
};
// UEFI 2.x table prefixes, with unused function pointers skipped.
struct Boot {
    uint8_t header[24];
    void* before_wait[9];
    Status (*wait)(uint64_t,void**,uint64_t*);
    void* before_locate[27];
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

const char* secure_boot(Runtime* rt){
    Guid global{0x8be4df61,0x93ca,0x11d2,{0xaa,0x0d,0,0xe0,0x98,3,0x2b,0x8c}};
    uint64_t n=1;
    uint8_t active=0;
    if(!rt||!rt->get||rt->get(u"SecureBoot",&global,nullptr,&n,&active)||n!=1||active>1)
        return "unknown";
    return active?"enabled":"disabled";
}
struct Report {
    tpm_capability::Banks banks{};
    Capability firmware{};
    bool has_firmware=false;
};
const char* check(Boot* boot,Report& report){
    Guid protocol{0x607f766c,0x7455,0x42be,{0x93,0x0b,0xe4,0xd7,0x6d,0xb2,0x72,0x0f}};
    void* interface=nullptr;
    if(boot->locate(&protocol,nullptr,&interface)||!interface)return "TCG2 protocol unavailable";
    auto* tpm=static_cast<Tcg2*>(interface);
    auto& fw=report.firmware;
    fw.size=sizeof(fw);
    report.has_firmware=tpm->capability&&!tpm->capability(tpm,&fw)&&
        fw.major==1&&fw.minor>=1&&fw.size>=sizeof(fw)&&fw.present;
    using namespace tpm_capability;
    uint8_t command[sizeof(request)],reply[limit];
    for(unsigned i=0;i<sizeof(request);++i)command[i]=request[i];
    for(auto& b:reply)*(volatile uint8_t*)&b=0;
    if(!tpm->submit||tpm->submit(tpm,sizeof(command),command,sizeof(reply),reply))
        return "TCG2 request failed";
    return parse(reply,sizeof(reply),&report.banks);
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
extern "C" Status efi_main(void*,System* system){
    if(!system||!system->boot||!system->output)return 1ull<<63|2;
    auto* out=system->output;
    print(out,"\r\nWyzarOS   /   Firmware check\r\n\r\nSecure Boot: ");
    print(out,secure_boot(system->runtime));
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
