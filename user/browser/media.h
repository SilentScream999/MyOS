#pragma once
#include <stdint.h>
typedef struct {uint32_t* pixels; unsigned width,height;} BrowserImage;
#ifdef __cplusplus
extern "C" {
#endif
int browser_scale(uint32_t* dst,int stride,int w,int h,const BrowserImage* source);
enum BrowserGzipResult { BROWSER_GZIP_OK, BROWSER_GZIP_INVALID, BROWSER_GZIP_LIMIT, BROWSER_GZIP_MEMORY };
// Separate destination. Discard its contents unless the whole stream verifies.
enum BrowserGzipResult browser_gzip_into(const char* bytes,unsigned* length,unsigned capacity,uint8_t* destination);
enum BrowserGzipResult browser_gzip_decode(char* bytes,unsigned* length,unsigned capacity,uint8_t* scratch);
int browser_gzip(char* bytes,unsigned* length,unsigned capacity);
typedef struct {
    void* inflater;
    char* bytes;
    unsigned capacity,size,members;
    int gzip,ended,finished,error;
} BrowserDocument;
int browser_document_init(BrowserDocument*,char*,unsigned,int gzip);
int browser_document_write(BrowserDocument*,const void*,unsigned,int final);
void browser_document_close(BrowserDocument*);

int browser_png(BrowserImage*,const void*,unsigned length);
int browser_jpeg(BrowserImage*,const void*,unsigned length);
int browser_webp(BrowserImage*,const void*,unsigned length);
void browser_drop_image(BrowserImage*);
#ifdef __cplusplus
}
#endif
