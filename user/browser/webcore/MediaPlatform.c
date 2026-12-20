#include "user/browser/ipc.h"
#include <stdint.h>
uint64_t video_clock_ms(void){return native_monotonic_ms();}
void video_overlap(void){}
// The restricted page decodes in software. It never submits native GPU jobs.
long doom_call(unsigned long nr,unsigned long a,unsigned long b,unsigned long c,unsigned long d,unsigned long e){
    (void)b;(void)c;(void)d;(void)e;
    return nr==35?native_platform_call(35,a,0,0):-1;
}
