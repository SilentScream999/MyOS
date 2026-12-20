#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "src/core/platform_clock.h"
#include "src/core/secure_random.h"
int main(){
    assert(platform_civil_seconds({1970,1,1,0,0,0})==0);
    assert(platform_civil_seconds({2000,1,1,0,0,0})==946684800);
    assert(platform_civil_seconds({2038,1,19,3,14,8})==2147483648ull);
    assert(!platform_civil_valid({2100,2,29,0,0,0})&&platform_civil_valid({2000,2,29,0,0,0}));
    assert(!platform_civil_valid({2026,2,31,0,0,0})&&!platform_civil_valid({2026,12,14,0,0,60}));
    for(uint64_t seconds=0;seconds<7258118400ull;seconds+=7919){auto civil=platform_seconds_civil(seconds);assert(platform_civil_valid(civil)&&platform_civil_seconds(civil)==seconds);}
    char stamp[21];assert(platform_format_utc(2147483648ull,stamp)==20&&!strcmp(stamp,"2038-01-19T03:14:08Z"));
    for(int offset=-840;offset<=840;++offset)for(unsigned confirmed=0;confirmed<2;++confirmed){
        PlatformClockProfile p{1,offset,confirmed,0},decoded{};char text[96];unsigned bytes=platform::clock_profile_format(p,text);
        assert(platform::clock_profile_parse(text,bytes,decoded)&&decoded.offset_minutes==offset&&decoded.confirmed==confirmed);
        for(unsigned length=0;length+2<bytes;++length)assert(!platform::clock_profile_parse(text,length,decoded));
        text[bytes]='x';assert(!platform::clock_profile_parse(text,bytes+1,decoded));
    }
    platform::Clock clock;clock.persistent=true;auto raw=PlatformCivil{2026,12,14,18,0,0};
    auto info=clock.sample(1,raw,true);assert((info.flags&PLATFORM_CLOCK_RTC_VALID)&&!(info.flags&PLATFORM_CLOCK_UTC_VALID));
    clock.apply({1,420,1,0},true);info=clock.sample(2,raw,true);assert((info.flags&PLATFORM_CLOCK_UTC_VALID)&&info.utc_seconds==info.raw_rtc_seconds+420*60);
    auto previous=info.utc_seconds;raw.second=1;info=clock.sample(1002,raw,true);assert(info.utc_seconds==previous+1);
    info=clock.sample(12000,raw,true);assert((info.flags&PLATFORM_CLOCK_FAULT)&&!(info.flags&PLATFORM_CLOCK_UTC_VALID));
    clock.apply({1,0,1,0},true);info=clock.sample(13000,raw,true);assert(info.flags&PLATFORM_CLOCK_UTC_VALID);
    raw.minute=59;raw.hour=17;info=clock.sample(14000,raw,true);assert((info.flags&PLATFORM_CLOCK_FAULT)&&!info.utc_seconds);
    clock.apply({1,0,1,0},true);info=clock.sample(15000,{2026,2,31,0,0,0},true);assert(!(info.flags&PLATFORM_CLOCK_RTC_VALID)&&!info.utc_seconds);
    clock.apply({1,60,1,0},true);info=clock.sample(20000,{1970,1,1,0,0,0},true);assert((info.flags&PLATFORM_CLOCK_UTC_VALID)&&info.utc_seconds==3600);
    clock.apply({1,0,1,0},true);clock.sample(21000,{2026,12,14,18,0,5},true);
    clock.sample(22000,{2026,12,14,18,0,4},true);clock.sample(23000,{2026,12,14,18,0,3},true);
    info=clock.sample(24000,{2026,12,14,18,0,2},true);assert((info.flags&PLATFORM_CLOCK_FAULT)&&!info.utc_seconds);
    const char* invalid_profiles[]={"WYZAR_TIME_V2\noffset_minutes=0\nconfirmed=1\n","WYZAR_TIME_V1\noffset_minutes=841\nconfirmed=1\n",
        "WYZAR_TIME_V1\noffset_minutes=-841\nconfirmed=1\n","WYZAR_TIME_V1\noffset_minutes=0\nconfirmed=2\n",
        "WYZAR_TIME_V1\noffset_minutes=\nconfirmed=1\n","WYZAR_TIME_V1\r\noffset_minutes=0\nconfirmed=1\n",
        "WYZAR_TIME_V1\noffset_minutes=0\nconfirmed=1\nconfirmed=1\n"};
    for(const char* text:invalid_profiles){PlatformClockProfile p{1,123,0,0};assert(!platform::clock_profile_parse(text,(unsigned)strlen(text),p)&&p.offset_minutes==123);}
    platform::Clock cachedClock;
    cachedClock.apply({1,0,1,0},true);
    unsigned reads=0;
    auto reader=[&](PlatformCivil& civil){++reads;civil={2026,12,14,18,0,0};return true;};
    assert(cachedClock.snapshot(1000,reader).flags&PLATFORM_CLOCK_UTC_VALID);
    for(unsigned t=1001;t<1100;++t)
        assert(cachedClock.snapshot(t,reader).monotonic_ms==t);
    assert(reads==1);
    cachedClock.snapshot(1100,reader);assert(reads==2);
    cachedClock.apply({1,0,0,0},true);
    assert(!(cachedClock.snapshot(1101,reader).flags&PLATFORM_CLOCK_UTC_VALID)&&reads==3);
    cachedClock.snapshot(1,reader);assert(reads==4);
    cachedClock.apply({1,0,1,0},true);
    auto failed=[](PlatformCivil&){return false;};
    assert(!(cachedClock.snapshot(2,failed).flags&PLATFORM_CLOCK_UTC_VALID));
    platform::Random random;uint8_t bytes[256];memset(bytes,0xa5,sizeof(bytes));unsigned calls=0;
    assert(random.fill(bytes,32,[&](uint64_t&){++calls;return true;})==-2&&!calls);
    random.sources=PLATFORM_RANDOM_RDSEED;uint64_t next=0x1122334455667788;
    assert(random.fill(bytes,256,[&](uint64_t& value){value=next++;++calls;return true;})==256&&calls==33);
    assert(random.generated==256&&bytes[0]==0x89&&bytes[1]==0x77);memset(bytes,0xa5,sizeof(bytes));
    assert(random.fill(bytes,32,[&](uint64_t&){++calls;return false;})==-11&&random.retries==1);
    for(uint8_t byte:bytes)assert(byte==0xa5);
    assert(random.fill(bytes,32,[&](uint64_t& value){value=next++;return true;})==32);
    assert(random.fill(bytes,1,[&](uint64_t& value){value=random.last;return true;})==-5&&random.failed);
    for(uint64_t stuck:{0ull,~0ull,0x1212121212121212ull}){platform::Random bad;bad.sources=2;memset(bytes,0xa5,sizeof(bytes));
        assert(bad.fill(bytes,1,[&](uint64_t& value){value=stuck;return true;})==-5&&bytes[0]==0xa5);}
    puts("PASS: UTC Gregorian bounds/epoch/2038/offsets/profile parsing, unconfirmed/stopped/backward clock rejection, hardware RNG source/retry/startup/repetition/zero/ones gates and atomic failure output");
}
