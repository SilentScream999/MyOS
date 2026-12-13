#ifndef WYZAR_ACPI_S1_SEQUENCE_H
#define WYZAR_ACPI_S1_SEQUENCE_H

#include <stdint.h>
#include <uacpi/acpi.h>

namespace acpi_s1 {
struct Registers { uint16_t event, control; unsigned type; };

// Caller masks interrupts. Restore fixed event and control bits even if
// firmware ignores the request and the bounded wait expires.
template<class Read,class Write,class Fence,class Expired>
static bool enter(Registers regs,Read read,Write write,Fence fence,Expired expired){
    constexpr uint16_t wake=ACPI_PM1_STS_WAKE_STS_MASK;
    constexpr uint16_t power=ACPI_PM1_STS_PWRBTN_STS_MASK;
    constexpr uint16_t sleep_bits=ACPI_PM1_CNT_SLP_TYP_MASK|ACPI_PM1_CNT_SLP_EN_MASK;
    uint16_t control=read(regs.control)&~ACPI_PM1_CNT_SLP_EN_MASK;
    uint16_t enabled=read(regs.event+2);
    write(regs.event,wake|power);
    write(regs.event+2,ACPI_PM1_EN_PWRBTN_EN_MASK);
    uint16_t request=(control&~sleep_bits)|(regs.type<<ACPI_PM1_CNT_SLP_TYP_IDX);
    write(regs.control,request);
    fence();
    write(regs.control,request|ACPI_PM1_CNT_SLP_EN_MASK);
    bool woke=false;
    for(;;){
        if(read(regs.event)&wake){woke=true;break;}
        if(expired())break;
    }
    write(regs.control,control);
    write(regs.event,wake|power);
    write(regs.event+2,enabled);
    return woke;
}
}

#endif
