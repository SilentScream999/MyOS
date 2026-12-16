#ifndef WYZAR_PLATFORM_ABI_H
#define WYZAR_PLATFORM_ABI_H
#include <stdint.h>
#define SYS_PLATFORM_CLOCK 241u
#define SYS_SECURE_RANDOM 242u
#define PLATFORM_CLOCK_VERSION 1u
#define PLATFORM_CLOCK_GET 0u
#define PLATFORM_CLOCK_SAVE 1u
#define PLATFORM_CLOCK_MONOTONIC_MS 2u
#define PLATFORM_CLOCK_RTC_VALID 1u
#define PLATFORM_CLOCK_UTC_VALID 2u
#define PLATFORM_CLOCK_CONFIRMED 4u
#define PLATFORM_CLOCK_SAVED 8u
#define PLATFORM_CLOCK_VOLATILE 16u
#define PLATFORM_CLOCK_BAD_PROFILE 32u
#define PLATFORM_CLOCK_FAULT 64u
#define PLATFORM_RANDOM_VERSION 1u
#define PLATFORM_RANDOM_GET 0u
#define PLATFORM_RANDOM_INFO 1u
#define PLATFORM_RANDOM_MAX 256u
#define PLATFORM_RANDOM_RDSEED 1u
#define PLATFORM_RANDOM_RDRAND 2u
#define PLATFORM_RANDOM_FAILED 4u
typedef struct PlatformClockProfile {uint32_t version;int32_t offset_minutes;uint32_t confirmed,flags;} PlatformClockProfile;
typedef struct PlatformClockInfo {
    uint32_t version,flags,source,reserved0;
    uint64_t utc_seconds,monotonic_ms,raw_rtc_seconds;
    int32_t offset_minutes;uint32_t generation;
    uint64_t reserved[2];
} PlatformClockInfo;
typedef struct PlatformRandomInfo {
    uint32_t version,flags,max_request,reserved;
    uint64_t generated_bytes,retry_failures,health_failures,reserved1;
} PlatformRandomInfo;
#endif
