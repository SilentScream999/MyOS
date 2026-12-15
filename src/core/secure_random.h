#ifndef WYZAR_SECURE_RANDOM_H
#define WYZAR_SECURE_RANDOM_H
#include "platform_abi.h"
namespace platform {
struct Random {
    uint32_t sources=0;bool failed=false,have_last=false;uint64_t last=0,generated=0,retries=0,health_failures=0;
    // Read returns carry/success and writes one 64-bit hardware value. There is
    // no timing, address, boot-counter or deterministic fallback source.
    template<class Read> int fill(uint8_t* output,unsigned bytes,Read read){
        if(!output||!bytes||bytes>PLATFORM_RANDOM_MAX)return -1;
        if(failed)return -5;if(!sources)return -2;
        uint8_t temporary[PLATFORM_RANDOM_MAX]{};unsigned at=0;int result=0;
        while(at<bytes){uint64_t value=0;bool available=false;
            for(unsigned attempt=0;attempt<128;++attempt)if(read(value)){available=true;break;}
            if(!available){++retries;result=-11;break;}
            if(!value||value==UINT64_MAX||(have_last&&value==last)){failed=true;++health_failures;result=-5;break;}
            if(!have_last){last=value;have_last=true;continue;} // Discard the startup comparison word.
            last=value;
            for(unsigned n=0;n<8&&at<bytes;++n)temporary[at++]=(uint8_t)(value>>(n*8));
        }
        if(!result){for(unsigned i=0;i<bytes;++i)output[i]=temporary[i];generated+=bytes;}
        for(unsigned i=0;i<sizeof(temporary);++i)((volatile uint8_t*)temporary)[i]=0;
        return result?result:(int)bytes;
    }
    PlatformRandomInfo info()const{return {1,sources|(failed?PLATFORM_RANDOM_FAILED:0),PLATFORM_RANDOM_MAX,0,generated,retries,health_failures,0};}
};
static_assert(sizeof(PlatformRandomInfo)==48);
}
#endif
