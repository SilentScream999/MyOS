#pragma once
#include <pthread.h>

enum { BROWSER_WORKER_SLOTS = 16 };
#ifdef __cplusplus
extern "C" {
#endif
// Returns the saved stack pointer while the worker is excluded from
// scheduling. Only a successful pin must be paired with an unpin.
void* browser_pin_stack(pthread_t);
void browser_unpin_stack(pthread_t);
#ifdef __cplusplus
}
#endif
