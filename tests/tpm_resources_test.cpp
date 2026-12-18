#include <cassert>
#include <cstdio>
#include <cstring>
#include "src/arch/tpm_resources.h"
using tpm_acpi::Resources;

template<class T> static void check_address(uacpi_resource& r,T& a){
    a.common.type=UACPI_RANGE_MEMORY;
    a.common.direction=UACPI_CONSUMER;
    a.common.fixed_min_address=a.common.fixed_max_address=UACPI_ADDRESS_FIXED;
    a.common.attribute.memory.write_status=UACPI_WRITABLE;
    a.minimum=0xf0000000;a.maximum=a.minimum+4095;a.address_length=4096;
    Resources valid;
    valid.collect(r);
    assert(valid.count==1&&!valid.problem(UACPI_STATUS_OK));
    assert(valid.ranges[0].contains(a.minimum+4048,48));
    assert(!valid.ranges[0].contains(a.minimum+4049,48));
    assert(valid.problem(UACPI_STATUS_INVALID_ARGUMENT));
    Resources rejected;
    a.translation_offset=4;rejected.collect(r);a.translation_offset=0;
    a.common.direction=UACPI_PRODUCER;rejected.collect(r);a.common.direction=UACPI_CONSUMER;
    a.common.type=UACPI_RANGE_IO;rejected.collect(r);a.common.type=UACPI_RANGE_MEMORY;
    a.common.fixed_max_address=0;rejected.collect(r);a.common.fixed_max_address=1;
    a.maximum--;rejected.collect(r);a.maximum++;
    a.common.attribute.memory.write_status=UACPI_NON_WRITABLE;rejected.collect(r);
    assert(!rejected.count&&rejected.unsupported&&rejected.readonly);
}
int main(){
    Resources d;
    assert(strstr(d.problem(UACPI_STATUS_OK),"no memory"));
    assert(strstr(d.problem(UACPI_STATUS_NOT_FOUND),"unavailable"));
    uacpi_resource r{};
    r.type=UACPI_RESOURCE_TYPE_FIXED_MEMORY32;
    r.fixed_memory32={UACPI_NON_WRITABLE,0xf0000000,4096};
    d.collect(r);assert(!d.count&&strstr(d.problem(UACPI_STATUS_OK),"read-only"));
    assert(strstr(d.problem(UACPI_STATUS_OK),"PCRs unchecked"));
    assert(strstr(d.problem(UACPI_STATUS_OK),"UEFI TPM probe"));
    r.fixed_memory32.write_status=UACPI_WRITABLE;
    d.collect(r);assert(d.count==1);
    r.type=UACPI_RESOURCE_TYPE_MEMORY32;
    r.memory32={UACPI_WRITABLE,0xf0001000,0xf0002000,0,4096};
    d.collect(r);assert(d.count==1);
    r.memory32.maximum=r.memory32.minimum;
    d.collect(r);assert(d.count==2);
    d.add(0xfffffff0,32,UACPI_WRITABLE);assert(d.count==2);
    for(unsigned i=0;i<7;++i)d.collect(r);
    assert(d.count==8&&d.problem(UACPI_STATUS_OK));
    r={};r.type=UACPI_RESOURCE_TYPE_ADDRESS32;check_address(r,r.address32);
    r={};r.type=UACPI_RESOURCE_TYPE_ADDRESS64;check_address(r,r.address64);
    r={};r.type=UACPI_RESOURCE_TYPE_ADDRESS64_EXTENDED;check_address(r,r.address64_extended);
    puts("PASS: TPM ACPI descriptor formats, bounds, permissions and diagnostics");
}
