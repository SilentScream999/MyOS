#ifndef WYZAR_GAME_INPUT_H
#define WYZAR_GAME_INPUT_H
#include <stdint.h>
// SYS_WIN_INPUT (231), ABI 20. USB HID usages, independent of text layout.
typedef struct GameInput {
    uint64_t tick_ms;
    uint8_t keys[32];
    uint32_t focused,buttons;
    int32_t x,y;
} GameInput;
#ifdef __cplusplus
static_assert(sizeof(GameInput)==56);
#else
_Static_assert(sizeof(GameInput)==56,"GameInput ABI");
#endif
#endif
