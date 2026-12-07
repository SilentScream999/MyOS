#ifndef WYZAR_RELATIVE_INPUT_H
#define WYZAR_RELATIVE_INPUT_H
#include <stdint.h>
// SYS_WIN_POINTER (232), ABI 21. Cumulative raw device counts since capture.
// Reads never consume motion. mode: 0 read, 1 capture, 2 release.
struct RelativeInput { int64_t x,y; uint32_t captured,buttons; };
static_assert(sizeof(RelativeInput)==24);
#endif
