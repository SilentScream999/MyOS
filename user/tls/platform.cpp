#define memcpy wyzar_tls_private_memcpy
#define memset wyzar_tls_private_memset
#include "user/native_memory.h"
#include "user/tls/platform.h"
#include "src/core/utc_time.h"
#include "mbedtls/platform.h"
#include "mbedtls/platform_util.h"
#include "user/native_platform.h"

static NativeHeap<8ull*1024*1024> tls_heap;
static int entropy_error;
extern "C" size_t wyzar_tls_heap_committed(){return tls_heap.committed;}
extern "C" int wyzar_tls_entropy_error(){return entropy_error;}
extern "C" void* wyzar_tls_calloc(size_t count,size_t size){
    if(!count||!size||count>SIZE_MAX/size)return nullptr;
    auto* pointer=tls_heap.allocate(count*size);if(pointer)memset(pointer,0,count*size);return pointer;
}
extern "C" void wyzar_tls_free(void* pointer){tls_heap.release(pointer);}
extern "C" int wyzar_tls_clock(PlatformClockInfo* info){
    return native_clock_info(info);
}
extern "C" int64_t wyzar_tls_time(int64_t* output){
    PlatformClockInfo info{};int64_t seconds=-1;
    if(wyzar_tls_clock(&info)==0&&(info.flags&PLATFORM_CLOCK_UTC_VALID))seconds=(int64_t)info.utc_seconds;
    if(output)*output=seconds;return seconds;
}
extern "C" mbedtls_ms_time_t mbedtls_ms_time(){
    auto milliseconds=native_monotonic_ms();
    return milliseconds==UINT64_MAX?0:(int64_t)milliseconds;
}
extern "C" struct tm* mbedtls_platform_gmtime_r(const mbedtls_time_t* value,struct tm* output){
    if(!value||!output||*value<0)return nullptr;
    auto t=platform_seconds_civil((uint64_t)*value);if(!platform_civil_valid(t))return nullptr;
    *output={};output->tm_sec=t.second;output->tm_min=t.minute;output->tm_hour=t.hour;output->tm_mday=t.day;
    output->tm_mon=t.month-1;output->tm_year=t.year-1900;output->tm_wday=(*value/86400+4)%7;
    output->tm_yday=(int)((*value-platform_civil_seconds({t.year,1,1,0,0,0}))/86400);return output;
}
extern "C" int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags,size_t* estimate,unsigned char* output,size_t size){
    if(!estimate||!output||!size||flags)return PSA_ERROR_NOT_SUPPORTED;
    *estimate=0;size_t at=0;entropy_error=0;
    while(at<size){unsigned n=(unsigned)((size-at)>256?256:size-at);int result=-11;
        for(unsigned attempt=0;attempt<32&&result==-11;++attempt){
            result=native_secure_random(output+at,n);if(result==-11)native_call(35,1);
        }
        if(result!=(int)n){entropy_error=result;mbedtls_platform_zeroize(output,size);return PSA_ERROR_INSUFFICIENT_ENTROPY;}
        at+=n;
    }
    *estimate=size*8;return 0;
}
