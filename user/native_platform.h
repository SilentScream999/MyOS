#ifndef WYZAR_NATIVE_PLATFORM_H
#define WYZAR_NATIVE_PLATFORM_H
#include "src/core/platform_abi.h"
static inline int64_t native_platform_call(uint64_t syscall,uint64_t first,uint64_t second,uint64_t third){
    int64_t result;__asm__ volatile("syscall":"=a"(result):"a"(syscall),"D"(first),"S"(second),"d"(third):"rcx","r11","memory");return result;
}
static inline int native_clock_info(PlatformClockInfo* info){
    volatile uint8_t* bytes=(volatile uint8_t*)info;for(unsigned i=0;i<sizeof(*info);++i)bytes[i]=0;info->version=1;
    return (int)native_platform_call(SYS_PLATFORM_CLOCK,PLATFORM_CLOCK_GET,(uint64_t)info,sizeof(*info));
}
static inline int native_clock_save(int32_t offset,unsigned confirmed){
    PlatformClockProfile profile={1,offset,confirmed,0};return (int)native_platform_call(SYS_PLATFORM_CLOCK,PLATFORM_CLOCK_SAVE,(uint64_t)&profile,sizeof(profile));
}
static inline int native_secure_random(void* bytes,unsigned size){return (int)native_platform_call(SYS_SECURE_RANDOM,(uint64_t)bytes,size,PLATFORM_RANDOM_GET);}
static inline int native_random_info(PlatformRandomInfo* info){
    volatile uint8_t* bytes=(volatile uint8_t*)info;for(unsigned i=0;i<sizeof(*info);++i)bytes[i]=0;info->version=1;
    return (int)native_platform_call(SYS_SECURE_RANDOM,(uint64_t)info,sizeof(*info),PLATFORM_RANDOM_INFO);
}
#endif
