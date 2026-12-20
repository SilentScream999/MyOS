#ifndef WYZAR_PLATFORM_CLOCK_H
#define WYZAR_PLATFORM_CLOCK_H
#include "platform_abi.h"
#include "utc_time.h"
namespace platform {
inline bool clock_profile_valid(const PlatformClockProfile& p){return p.version==1&&p.offset_minutes>=-840&&p.offset_minutes<=840&&p.confirmed<=1&&!p.flags;}
inline unsigned clock_profile_format(const PlatformClockProfile& p,char* output){
    const char* prefix="WYZAR_TIME_V1\noffset_minutes=";unsigned at=0;while(*prefix)output[at++]=*prefix++;
    int offset=p.offset_minutes;if(offset<0){output[at++]='-';offset=-offset;}
    char digits[4];unsigned n=0;do{digits[n++]=(char)('0'+offset%10);offset/=10;}while(offset);
    while(n)output[at++]=digits[--n];prefix="\nconfirmed=";while(*prefix)output[at++]=*prefix++;
    output[at++]=(char)('0'+p.confirmed);output[at++]='\n';output[at]=0;return at;
}
inline bool clock_profile_parse(const char* input,unsigned size,PlatformClockProfile& result){
    const char* prefix="WYZAR_TIME_V1\noffset_minutes=";unsigned at=0;
    while(*prefix){if(at==size||input[at++]!=*prefix++)return false;}
    bool negative=false;if(at<size&&input[at]=='-'){negative=true;++at;}
    unsigned value=0,digits=0;while(at<size&&input[at]>='0'&&input[at]<='9'){
        if(++digits>3)return false;value=value*10+(unsigned)(input[at++]-'0');}
    if(!digits)return false;prefix="\nconfirmed=";while(*prefix){if(at==size||input[at++]!=*prefix++)return false;}
    if(at==size||input[at]<'0'||input[at]>'1')return false;
    PlatformClockProfile candidate{1,negative?-(int32_t)value:(int32_t)value,(uint32_t)(input[at++]-'0'),0};
    if(at<size&&input[at]=='\n')++at;if(at!=size||!clock_profile_valid(candidate))return false;result=candidate;return true;
}
struct Clock {
    PlatformClockProfile profile{1,0,0,0};bool saved=false,persistent=false,bad_profile=false,fault=false,have_sample=false;
    uint32_t generation=1;uint64_t last_raw=0,last_progress_ms=0;
    PlatformClockInfo cached{};
    uint64_t cached_ms=0;
    bool cached_valid=false;
    // Sample hardware at most ten times per second. Profile changes force
    // a fresh sample immediately, including changes that invalidate UTC.
    template<class Read> PlatformClockInfo snapshot(uint64_t milliseconds,Read read){
        if(!cached_valid || milliseconds<cached_ms || milliseconds-cached_ms>=100){
            PlatformCivil raw{};
            bool valid=read(raw);
            cached=sample(milliseconds,raw,valid);
            cached_ms=milliseconds;cached_valid=true;
        }
        auto result=cached;
        result.monotonic_ms=milliseconds;
        return result;
    }
    void apply(const PlatformClockProfile& p,bool stored){cached_valid=false;profile=p;saved=stored;fault=have_sample=false;last_raw=last_progress_ms=0;++generation;}
    PlatformClockInfo sample(uint64_t milliseconds,PlatformCivil raw,bool readable){
        PlatformClockInfo info{};info.version=1;info.monotonic_ms=milliseconds;info.offset_minutes=profile.offset_minutes;info.generation=generation;
        info.flags=(profile.confirmed?PLATFORM_CLOCK_CONFIRMED:0)|(saved?PLATFORM_CLOCK_SAVED:0)|
            (!persistent?PLATFORM_CLOCK_VOLATILE:0)|(bad_profile?PLATFORM_CLOCK_BAD_PROFILE:0);
        if(readable&&platform_civil_valid(raw)){
            uint64_t seconds=platform_civil_seconds(raw);info.raw_rtc_seconds=seconds;info.flags|=PLATFORM_CLOCK_RTC_VALID;info.source=1;
            if(have_sample&&seconds+2<last_raw)fault=true;
            if(!have_sample||seconds>last_raw){have_sample=true;last_raw=seconds;last_progress_ms=milliseconds;}
            else if(milliseconds-last_progress_ms>10000)fault=true;
            int64_t utc=(int64_t)seconds+(int64_t)profile.offset_minutes*60;
            if(profile.confirmed&&!fault&&utc>0&&utc<=7258118399ll){info.utc_seconds=(uint64_t)utc;info.flags|=PLATFORM_CLOCK_UTC_VALID;}
        }
        if(fault)info.flags|=PLATFORM_CLOCK_FAULT;return info;
    }
};
static_assert(sizeof(PlatformClockInfo)==64&&sizeof(PlatformClockProfile)==16);
}
#endif
