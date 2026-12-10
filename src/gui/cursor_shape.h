#ifndef WYZAR_CURSOR_SHAPE_H
#define WYZAR_CURSOR_SHAPE_H
#include <stdint.h>
// Resize edges occupy bits 0..3. Selection uses the same cached cursor path,
// with its hotspot exactly at the intersection of the two arms.
constexpr unsigned CURSOR_CROSSHAIR=1u<<4;
static uint32_t selection_cursor_pixel(int x,int y){
    int ax=x<0?-x:x,ay=y<0?-y:y;
    if((!ay&&ax<=8)||(!ax&&ay<=8))return 0xfff8f3ff;
    if((ay<=1&&ax<=9)||(ax<=1&&ay<=9))return 0xff17121e;
    return 0;
}
#endif
