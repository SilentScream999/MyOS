#pragma once
#include <stdint.h>
#include "ipc.h"
#define PAINT_LIMIT 65536u
#define PAINT_PAPER 0xfffaf9fcu
typedef struct {
    uint32_t width,height,length;
} PaintFrame;
typedef struct {
    int16_t x,y;
    uint8_t size,count;
    uint16_t reserved;
    uint32_t color;
} PaintRun;
#ifdef __cplusplus
extern "C" {
#endif
// Cache keys change with page, scroll position, tab and viewport.
int raster_begin(uint64_t revision,unsigned width,unsigned height);
void raster_text(int x,int y,unsigned size,const char* text,unsigned count,uint32_t color);
enum { RASTER_LOCAL, RASTER_READY, RASTER_PENDING };
int raster_draw(uint32_t* destination);
int raster_tick(void);
void raster_close(void);
#ifdef __cplusplus
}
#endif
