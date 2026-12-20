#ifndef WYZAR_PLATFORM_SERVICE_H
#define WYZAR_PLATFORM_SERVICE_H
#include "platform_clock.h"
#include "secure_random.h"
#include "user_memory.h"
#include "irq_spinlock.h"
#include "../arch/rtc.h"
namespace platform_service {
static RecursiveSpinLock lock;
static platform::Clock clock;
static platform::Random random;
static bool loaded=false,saving=false,random_detected=false;
static constexpr const char* clock_path="/etc/time.cfg";
static void load(bool persistent){
    PlatformClockProfile p{1,0,0,0};bool found=false,invalid=false;
    {storage_guard storage;file input{};
        if(vfs_open(clock_path,0,&input)==0){char bytes[96];uint64_t size=input.vn->size;
            found=size&&size<sizeof(bytes)&&vfs_read(&input,bytes,size)==size&&platform::clock_profile_parse(bytes,(unsigned)size,p);
            invalid=!found;vfs_close(&input);}
    }
    IrqSpinGuard guard(lock);clock.persistent=persistent;clock.bad_profile=invalid;
    clock.apply(found?p:PlatformClockProfile{1,0,0,0},found);loaded=true;
}
static PlatformClockInfo snapshot(){
    return clock.snapshot(g_tick_count,[](PlatformCivil& civil){
        RtcTime raw{};
        bool valid=rtc_read_unadjusted(&raw);
        civil={raw.year,raw.month,raw.day,raw.hour,raw.minute,raw.second};
        return valid;
    });
}
__attribute__((noinline)) static int64_t clock_control(uint64_t action,uint64_t buffer,uint64_t size){
    if(!g_current_task)return -1;
    // Elapsed-time callers need no CMOS access or wall-clock validation.
    if(action==PLATFORM_CLOCK_MONOTONIC_MS)return buffer||size?-1:(int64_t)g_tick_count;
    if(action==PLATFORM_CLOCK_GET){
        if(size!=sizeof(PlatformClockInfo)||!user_memory::user_range(buffer,size,true))return -1;
        uint32_t version;net::copy(&version,(void*)buffer,4);if(version!=1)return -1;
        PlatformClockInfo info;{IrqSpinGuard guard(lock);info=snapshot();}net::copy((void*)buffer,&info,sizeof(info));return 0;
    }
    if(action!=PLATFORM_CLOCK_SAVE||size!=sizeof(PlatformClockProfile)||!user_memory::user_range(buffer,size,false))return -1;
    PlatformClockProfile p;net::copy(&p,(void*)buffer,sizeof(p));if(!platform::clock_profile_valid(p))return -1;
    {IrqSpinGuard guard(lock);if(!loaded||saving)return -2;saving=true;}
    char text[96];unsigned bytes=platform::clock_profile_format(p,text);bool stored=false;
    {storage_guard storage;stored=vfs_mkdir_p("/etc")==0&&vfs_replace(clock_path,text,bytes)==0;}
    IrqSpinGuard guard(lock);saving=false;if(!stored)return -5;
    clock.bad_profile=false;clock.apply(p,true);return 0;
}
static void detect_random(){
    if(random_detected)return;random_detected=true;
    uint32_t a,b,c,d;asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0),"c"(0));uint32_t maximum=a;
    if(maximum>=1){asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));if(c&(1u<<30))random.sources|=PLATFORM_RANDOM_RDRAND;}
    if(maximum>=7){asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(7),"c"(0));if(b&(1u<<18))random.sources|=PLATFORM_RANDOM_RDSEED;}
}
static bool random_word(uint64_t& value){
    uint8_t carry;
    if(random.sources&PLATFORM_RANDOM_RDSEED)asm volatile("rdseed %0; setc %1":"=&r"(value),"=qm"(carry)::"cc");
    else asm volatile("rdrand %0; setc %1":"=&r"(value),"=qm"(carry)::"cc");
    if(!carry)asm volatile("pause");return carry;
}
__attribute__((noinline)) static int64_t random_control(uint64_t buffer,uint64_t size,uint64_t action){
    if(!g_current_task)return -1;
    if(action==PLATFORM_RANDOM_INFO){
        if(size!=sizeof(PlatformRandomInfo)||!user_memory::user_range(buffer,size,true))return -1;
        uint32_t version;net::copy(&version,(void*)buffer,4);if(version!=1)return -1;
        PlatformRandomInfo info;{IrqSpinGuard guard(lock);detect_random();info=random.info();}net::copy((void*)buffer,&info,sizeof(info));return 0;
    }
    if(action||!size||size>PLATFORM_RANDOM_MAX||!user_memory::user_range(buffer,size,true))return -1;
    IrqSpinGuard guard(lock);detect_random();return random.fill((uint8_t*)buffer,(unsigned)size,random_word);
}
}
#endif
