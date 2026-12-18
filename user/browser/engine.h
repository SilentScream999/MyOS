#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void browser_runtime_init(void);
int browser_page_write(char*,size_t,size_t,const unsigned char*,size_t);
void browser_page_close(void);
void browser_runtime_shutdown(void);
int browser_text_init(void);
void browser_text_shutdown(void);
// Returns advance in whole pixels. Optional byte-indexed cluster widths use
// -1 for continuation bytes, including combining marks and ligatures.
int browser_shape(int size,const char* text,unsigned len,int* advances);
void browser_paint(uint32_t* pixels,int w,int h,int x,int y,int size,
                   const char* text,unsigned len,uint32_t color);
void browser_dispatch(void (*step)(void));
#ifdef __cplusplus
}
#endif
