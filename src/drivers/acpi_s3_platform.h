#pragma once
#include <stdint.h>

enum class S3DefaultPlatform { None, E470, QemuQ35 };
struct S3BootProfile {
    const char* oem;
    const char* table;
    unsigned type,sci,event_port,control_port,online,detected;
    bool x2apic,tcg,verified_ec_firmware,owned_ec;
};
// Only firmware/CPU layouts already exercised by the native and virtual
// resume paths may opt into S3 automatically. Device readiness is checked later.
static inline S3DefaultPlatform s3_default_platform(const S3BootProfile& p){
    if(!p.oem||!p.table||p.online<2||p.online!=p.detected||p.x2apic||p.sci!=9)
        return S3DefaultPlatform::None;
    auto equal=[](const char* a,const char* b,unsigned n){
        for(unsigned i=0;i<n;++i)if(a[i]!=b[i])return false;
        return true;
    };
    if(!p.tcg&&equal(p.oem,"LENOVO",6)&&equal(p.table,"TP-R0D  ",8)&&
       p.type==5&&p.event_port==0x1800&&p.control_port==0x1804&&
       p.verified_ec_firmware&&p.owned_ec)return S3DefaultPlatform::E470;
    if(p.tcg&&equal(p.oem,"BOCHS ",6)&&equal(p.table,"BXPC    ",8)&&
       p.type==1&&p.event_port==0x600&&p.control_port==0x604)
        return S3DefaultPlatform::QemuQ35;
    return S3DefaultPlatform::None;
}
