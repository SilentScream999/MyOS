#ifndef WYZAR_NATIVE_IMAGE_HEAP_H
#define WYZAR_NATIVE_IMAGE_HEAP_H
#include "src/gui/image.h"
#include "native_memory.h"
static NativeHeap<48ull*1024*1024> native_image_heap;
void* image_allocate(uint64_t size){
    return native_image_heap.allocate(size);
}
void image_deallocate(void* pointer){
    native_image_heap.release(pointer);
}
#if !defined(NATIVE_HOST_TEST) && !defined(NATIVE_RUNTIME_MEMORY)
extern "C" int memcmp(const void* a,const void* b,unsigned long n){auto* x=(const uint8_t*)a;auto* y=(const uint8_t*)b;for(unsigned long i=0;i<n;++i)if(x[i]!=y[i])return x[i]<y[i]?-1:1;return 0;}
extern "C" void* memmove(void* dst,const void* src,unsigned long n){auto* d=(uint8_t*)dst;auto* s=(const uint8_t*)src;if(d<s){for(unsigned long i=0;i<n;++i)d[i]=s[i];}else for(unsigned long i=n;i;--i)d[i-1]=s[i-1];return dst;}
#endif
#endif
