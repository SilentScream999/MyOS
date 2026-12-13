#include <cassert>
#include <initializer_list>
#include "../src/drivers/acpi_s1_sequence.h"

int main(){
    constexpr acpi_s1::Registers regs{0x400,0x404,3};
    constexpr uint16_t wake=ACPI_PM1_STS_WAKE_STS_MASK;
    constexpr uint16_t enable=ACPI_PM1_CNT_SLP_EN_MASK;
    constexpr uint16_t original_control=1|(5<<ACPI_PM1_CNT_SLP_TYP_IDX);
    constexpr uint16_t original_events=1<<5;
    for(bool firmware_wakes:{true,false}){
        // Start with a stale firmware wake bit and an unrelated enabled event.
        uint16_t status=wake, control=original_control, events=original_events;
        bool fences_flushed=false, requested=false;
        int polls=0;
        auto read=[&](uint16_t port){
            if(port==regs.control)return control;
            if(port==regs.event+2)return events;
            assert(port==regs.event&&requested);
            if(firmware_wakes&&++polls==3)status|=wake;
            return status;
        };
        auto write=[&](uint16_t port,uint16_t value){
            if(port==regs.event){status&=~value;return;}
            if(port==regs.event+2){events=value;return;}
            assert(port==regs.control);
            if(value&enable){
                assert(fences_flushed&&!requested&&status==0&&events==ACPI_PM1_EN_PWRBTN_EN_MASK);
                assert(value==(control|enable));
                assert((control&ACPI_PM1_CNT_SLP_TYP_MASK)==(regs.type<<ACPI_PM1_CNT_SLP_TYP_IDX));
                requested=true;
            }
            control=value;
        };
        unsigned retries=0;
        bool ok=acpi_s1::enter(regs,read,write,[&]{assert(!requested);fences_flushed=true;},[&]{return ++retries==5;});
        assert(requested&&ok==firmware_wakes);
        assert(control==original_control&&events==original_events&&status==0);
        assert(retries==(firmware_wakes?2u:5u));
    }
}
