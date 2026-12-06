#include <cassert>
#include <cstdio>
#include <initializer_list>
#define STORAGE_HOST_TEST
#include "../src/fs/file_time.h"
int main(){
    assert(file_time_encode({2026,12,5,12,0,0})==1796472000);
    assert(file_time_encode({2000,2,29,0,0,0})==951782400);
    assert(file_time_encode({2038,1,19,4,0,0})==2147486400ull);
    assert(file_time_encode({2107,1,1,0,0,0})==4323283200ull);
    for(RtcTime invalid: {RtcTime{2100,2,29,0,0,0},RtcTime{2026,4,31,0,0,0},RtcTime{2026,0,1,0,0,0},RtcTime{2026,1,1,24,0,0}})assert(!file_time_encode(invalid));
    file_time_source=[](RtcTime* out){*out={2026,12,5,12,0,0};return true;};
    uint64_t expected=1796472000ull+(int64_t)(RTC_UTC_OFFSET_MIN-CLOCK_UTC_OFFSET_MIN)*60;
    assert(file_time_now()==expected);
    auto date=file_time_decode(expected);assert(date.year==2026&&date.month==12&&date.day==5&&date.hour==12&&date.minute==0);
    assert(!file_time_decode(0).year&&!file_time_decode(0x380000000ull).year);
    file_time_source=[](RtcTime*){return false;};assert(!file_time_now());
    puts("PASS: UTC conversion, RTC/display offsets, leap years, invalid dates and extended seconds");
}
