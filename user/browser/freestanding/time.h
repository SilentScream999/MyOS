#pragma once
#include <stdint.h>
typedef int64_t time_t;
typedef int clockid_t;
struct timespec {time_t tv_sec;long tv_nsec;};
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
#ifdef __cplusplus
extern "C" {
#endif
int clock_gettime(clockid_t,struct timespec*);
int nanosleep(const struct timespec*,struct timespec*);
time_t time(time_t*);
#ifdef __cplusplus
}
#endif
