#ifndef WYZAR_TLS_PLATFORM_H
#define WYZAR_TLS_PLATFORM_H
#include "src/core/platform_abi.h"
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
int wyzar_tls_clock(PlatformClockInfo*);
int wyzar_tls_entropy_error(void);
size_t wyzar_tls_heap_committed(void);
#ifdef __cplusplus
}
#endif
#endif
