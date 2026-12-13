#include <cassert>
#include <cstring>
#include "../src/drivers/acpi_s3_platform.h"
int main(){
    S3BootProfile e{"LENOVO","TP-R0D  ",5,9,0x1800,0x1804,4,4,false,false,true,true};
    assert(s3_default_platform(e)==S3DefaultPlatform::E470);
    auto rejected=[](S3BootProfile p){assert(s3_default_platform(p)==S3DefaultPlatform::None);};
    auto p=e;p.verified_ec_firmware=false;rejected(p);
    p=e;p.owned_ec=false;rejected(p);
    p=e;p.tcg=true;rejected(p);
    p=e;p.type=1;rejected(p);
    p=e;p.event_port=0x600;rejected(p);
    p=e;p.control_port=0x604;rejected(p);
    p=e;p.sci=10;rejected(p);
    p=e;p.online=1;rejected(p);
    p=e;p.detected=8;rejected(p);
    p=e;p.x2apic=true;rejected(p);
    for(unsigned i=0;i<14;++i){
        char id[6],table[8];memcpy(id,e.oem,6);memcpy(table,e.table,8);
        if(i<6)id[i]^=1;else table[i-6]^=1;
        p=e;p.oem=id;p.table=table;rejected(p);
    }
    S3BootProfile q{"BOCHS ","BXPC    ",1,9,0x600,0x604,4,4,false,true,false,false};
    assert(s3_default_platform(q)==S3DefaultPlatform::QemuQ35);
    p=q;p.tcg=false;rejected(p);
    p=q;p.event_port=0xb000;rejected(p); // Do not broaden to untested chipsets.
    p=q;p.online=p.detected=1;rejected(p); // Preserve the single-CPU fallback.
}
