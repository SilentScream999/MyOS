#include "user/native_ui.h"
#include "user/native_platform.h"
#include "src/core/platform_clock.h"

volatile uint32_t platform_security_result=1,platform_security_stage=0;
static PlatformClockInfo clock_info;
static PlatformRandomInfo random_info;
static uint8_t random_bytes[256];
static void finish(unsigned code){platform_security_result=code;for(;;)native_call(35,100);}
static void check(bool value,unsigned code){if(!value)finish(code);}
static void read_clock(){check(native_clock_info(&clock_info)==0,10);}
static int random_fill(unsigned size){
    int result=-11;
    for(unsigned i=0;i<100&&result==-11;++i){result=native_secure_random(random_bytes,size);if(result==-11)native_call(35,10);}
    return result;
}
static void verify_saved(int offset,unsigned confirmed){
    file_info stat{};check(sys_stat("/etc/time.cfg",&stat)==0&&stat.size<96,20);
    char text[96];int64_t fd=(int64_t)sys_open("/etc/time.cfg",0);check(fd>=0,21);
    unsigned n=sys_read(fd,text,sizeof(text));sys_close(fd);PlatformClockProfile profile{};
    check(platform::clock_profile_parse(text,n,profile)&&profile.offset_minutes==offset&&profile.confirmed==confirmed,22);
}
static void marker(char next){char bytes[2]={next,'\n'};check(sys_replace("/etc/platform-test.cfg",bytes,2)==0,23);}
static void wait_for_save(unsigned stage,int offset,unsigned confirmed){
    uint32_t previous=clock_info.generation;platform_security_stage=stage;
    for(unsigned i=0;i<6000;++i){native_call(35,10);read_clock();if(clock_info.generation!=previous)break;}
    check(clock_info.generation!=previous&&clock_info.offset_minutes==offset,24);
    check(!!(clock_info.flags&PLATFORM_CLOCK_UTC_VALID)==!!confirmed,25);
    check(!!(clock_info.flags&PLATFORM_CLOCK_CONFIRMED)==!!confirmed,26);
    check((clock_info.flags&PLATFORM_CLOCK_SAVED)&&!(clock_info.flags&PLATFORM_CLOCK_BAD_PROFILE),27);
    if(confirmed)check(clock_info.utc_seconds==clock_info.raw_rtc_seconds+(int64_t)offset*60,28);
    verify_saved(offset,confirmed);
}
extern "C" void _start(){
    char saved[4]{};unsigned boot=1;int64_t fd=(int64_t)sys_open("/etc/platform-test.cfg",0);
    if(fd>=0){check(sys_read(fd,saved,sizeof(saved))>=1,29);sys_close(fd);boot=saved[0]-'0';}
    read_clock();bool session=clock_info.flags&PLATFORM_CLOCK_VOLATILE;
    check(clock_info.version==1&&clock_info.source==1&&(clock_info.flags&PLATFORM_CLOCK_RTC_VALID),30);
    check(!clock_info.reserved0&&!clock_info.reserved[0]&&!clock_info.reserved[1],31);
    check(native_platform_call(SYS_PLATFORM_CLOCK,0,0xffff800000000000ull,sizeof(clock_info))==-1,32);
    check(native_platform_call(SYS_PLATFORM_CLOCK,0,(uint64_t)&clock_info,sizeof(clock_info)-1)==-1,33);
    clock_info.version=2;check(native_platform_call(SYS_PLATFORM_CLOCK,0,(uint64_t)&clock_info,sizeof(clock_info))==-1,34);read_clock();
    PlatformClockProfile bad={1,841,1,0};check(native_platform_call(SYS_PLATFORM_CLOCK,1,(uint64_t)&bad,sizeof(bad))==-1,35);
    bad={1,0,2,0};check(native_platform_call(SYS_PLATFORM_CLOCK,1,(uint64_t)&bad,sizeof(bad))==-1,36);
    bad={1,0,1,1};check(native_platform_call(SYS_PLATFORM_CLOCK,1,(uint64_t)&bad,sizeof(bad))==-1,37);
    check(native_platform_call(SYS_PLATFORM_CLOCK,2,(uint64_t)&clock_info,sizeof(clock_info))==-1,38);
    check(native_platform_call(SYS_PLATFORM_CLOCK,PLATFORM_CLOCK_MONOTONIC_MS,0,0)>=(int64_t)clock_info.monotonic_ms,80);
    check(native_secure_random((void*)0xffff800000000000ull,32)==-1,40);
    check(native_secure_random(random_bytes,0)==-1&&native_secure_random(random_bytes,257)==-1,41);
    check(native_platform_call(SYS_SECURE_RANDOM,(uint64_t)&random_info,sizeof(random_info)-1,1)==-1,42);
    random_info.version=2;check(native_platform_call(SYS_SECURE_RANDOM,(uint64_t)&random_info,sizeof(random_info),1)==-1,43);
    check(native_platform_call(SYS_SECURE_RANDOM,(uint64_t)random_bytes,1,2)==-1,44);
    // An output spanning an unmapped page must fail before modifying its prefix.
    uint64_t page=native_call(238,4096);check(page&&page<0x800000000000ull,45);
    uint8_t* edge=(uint8_t*)(page+4096-16);for(unsigned i=0;i<16;++i)edge[i]=0xa5;
    check(native_secure_random(edge,32)==-1,46);for(unsigned i=0;i<16;++i)check(edge[i]==0xa5,47);
    check(native_random_info(&random_info)==0&&random_info.max_request==256&&!random_info.reserved&&!random_info.reserved1,48);
    bool source=random_info.flags&(PLATFORM_RANDOM_RDSEED|PLATFORM_RANDOM_RDRAND);
    check(source==(boot!=2),49);
    if(source){
        check(random_fill(256)==256,50);uint8_t first[256];memcpy(first,random_bytes,256);
        check(random_fill(256)==256,51);bool different=false;
        for(unsigned i=0;i<256;++i)different|=first[i]!=random_bytes[i];check(different,51);
        check(native_random_info(&random_info)==0&&random_info.generated_bytes==512&&!random_info.health_failures,52);
    }else{
        memset(random_bytes,0xa5,sizeof(random_bytes));check(random_fill(256)==-2,53);
        for(unsigned i=0;i<256;++i)check(random_bytes[i]==0xa5,54);
    }
    if(session){
        check(!(clock_info.flags&(PLATFORM_CLOCK_UTC_VALID|PLATFORM_CLOCK_SAVED)),60);
        check(native_clock_save(0,1)==0,61);read_clock();
        check((clock_info.flags&PLATFORM_CLOCK_UTC_VALID)&&(clock_info.flags&PLATFORM_CLOCK_VOLATILE),62);
        verify_saved(0,1);finish(0x7104);
    }
    if(boot==1){
        check(!(clock_info.flags&(PLATFORM_CLOCK_UTC_VALID|PLATFORM_CLOCK_SAVED|PLATFORM_CLOCK_BAD_PROFILE)),63);
        check(sys_mkdir("/etc/time.cfg",0)==0,64);uint32_t generation=clock_info.generation;
        check(native_clock_save(0,1)==-5,65);read_clock();
        check(clock_info.generation==generation&&!(clock_info.flags&PLATFORM_CLOCK_UTC_VALID),66);
        check(sys_rmdir("/etc/time.cfg")==0,67);wait_for_save(11,420,1);marker('2');finish(0x7101);
    }
    if(boot==2){
        check((clock_info.flags&PLATFORM_CLOCK_UTC_VALID)&&(clock_info.flags&PLATFORM_CLOCK_SAVED)&&clock_info.offset_minutes==420,68);
        verify_saved(420,1);wait_for_save(21,0,0);
        check(sys_replace("/etc/time.cfg","broken\n",7)==0,69);marker('3');finish(0x7102);
    }
    check(boot==3&&(clock_info.flags&PLATFORM_CLOCK_BAD_PROFILE)&&!(clock_info.flags&PLATFORM_CLOCK_UTC_VALID),70);
    wait_for_save(31,0,1);finish(0x7103);
}
