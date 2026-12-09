#ifndef WYZAR_NATIVE_IMAGE_HEAP_H
#define WYZAR_NATIVE_IMAGE_HEAP_H
#include "src/gui/image.h"
struct alignas(16) NativeImageBlock {uint64_t size;NativeImageBlock* next;bool free;};
alignas(16) static uint8_t native_image_memory[48ull*1024*1024];
static NativeImageBlock* native_image_head;
void* image_allocate(uint64_t size){
    if(!size||size>sizeof(native_image_memory)-sizeof(NativeImageBlock))return nullptr;
    size=(size+15)&~15ull;
    if(!native_image_head){native_image_head=(NativeImageBlock*)native_image_memory;*native_image_head={sizeof(native_image_memory)-sizeof(NativeImageBlock),nullptr,true};}
    for(auto* b=native_image_head;b;b=b->next)if(b->free&&b->size>=size){
        if(b->size>=size+sizeof(NativeImageBlock)+16){auto* n=(NativeImageBlock*)((uint8_t*)(b+1)+size);*n={b->size-size-sizeof(NativeImageBlock),b->next,true};b->next=n;b->size=size;}
        b->free=false;return b+1;}
    return nullptr;
}
void image_deallocate(void* pointer){
    if(!pointer)return;((NativeImageBlock*)pointer-1)->free=true;
    for(auto* b=native_image_head;b&&b->next;){if(b->free&&b->next->free){b->size+=sizeof(NativeImageBlock)+b->next->size;b->next=b->next->next;}else b=b->next;}
}
#ifndef NATIVE_HOST_TEST
extern "C" int memcmp(const void* a,const void* b,unsigned long n){auto* x=(const uint8_t*)a;auto* y=(const uint8_t*)b;for(unsigned long i=0;i<n;++i)if(x[i]!=y[i])return x[i]<y[i]?-1:1;return 0;}
extern "C" void* memmove(void* dst,const void* src,unsigned long n){auto* d=(uint8_t*)dst;auto* s=(const uint8_t*)src;if(d<s){for(unsigned long i=0;i<n;++i)d[i]=s[i];}else for(unsigned long i=n;i;--i)d[i-1]=s[i-1];return dst;}
#endif
#endif
