#define memcpy wyzar_wifi_private_memcpy
#define memset wyzar_wifi_private_memset
#include "user/native_memory.h"
#include "user/native_platform.h"
#include "mbedtls/platform.h"
static NativeHeap<1024ull*1024> wifi_crypto_heap;
extern "C" void* wyzar_wifi_calloc(size_t count,size_t bytes){
    if(!count||!bytes||count>SIZE_MAX/bytes)return nullptr;
    void* p=wifi_crypto_heap.allocate(count*bytes);if(p)memset(p,0,count*bytes);return p;
}
extern "C" void wyzar_wifi_free(void* p){wifi_crypto_heap.release(p);}
extern "C" int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags,size_t* estimate,unsigned char* output,size_t size){
    if(flags||!estimate||!output||!size)return PSA_ERROR_NOT_SUPPORTED;*estimate=0;
    size_t at=0;
    while(at<size){unsigned bytes=(unsigned)((size-at)>256?256:size-at);int result=-11;
        for(unsigned attempt=0;attempt<32&&result==-11;++attempt){result=native_secure_random(output+at,bytes);if(result==-11)native_call(35,1);}
        if(result!=(int)bytes){for(size_t i=0;i<size;++i)((volatile unsigned char*)output)[i]=0;return PSA_ERROR_INSUFFICIENT_ENTROPY;}at+=bytes;
    }*estimate=size*8;return PSA_SUCCESS;
}
