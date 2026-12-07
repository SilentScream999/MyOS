// Small native replacements for FFmpeg's optional logging, entropy and time
// adapters. Video decoding needs no device files, wall clock, TLS or threads.
#include <libavutil/log.h>
#include <libavutil/random_seed.h>
#include <libavutil/time.h>
#include <stdint.h>
#include <stddef.h>
#include <time.h>
extern uint64_t video_clock_ms(void);
void av_log(void*a,int b,const char*c,...){(void)a;(void)b;(void)c;}
void av_vlog(void*a,int b,const char*c,va_list d){(void)a;(void)b;(void)c;(void)d;}
void av_log_once(void*a,int b,int c,int*s,const char*f,...){(void)a;(void)b;(void)c;(void)f;*s=1;}
int av_log_get_level(void){return AV_LOG_QUIET;}
void av_log_set_level(int x){(void)x;}
void av_log_set_callback(void(*f)(void*,int,const char*,va_list)){(void)f;}
void av_log_default_callback(void*a,int b,const char*c,va_list d){(void)a;(void)b;(void)c;(void)d;}
void av_log_set_flags(int x){(void)x;}
int av_log_get_flags(void){return 0;}
const char*av_default_item_name(void*ctx){const AVClass*c=*(const AVClass**)ctx;return c?c->class_name:"video";}
void avpriv_request_sample(void*a,const char*b,...){(void)a;(void)b;}
void avpriv_report_missing_feature(void*a,const char*b,...){(void)a;(void)b;}
int64_t av_gettime(void){return video_clock_ms()*1000;}
int64_t av_gettime_relative(void){return av_gettime();}
int av_gettime_relative_is_monotonic(void){return 1;}
extern long doom_call(unsigned long,unsigned long,unsigned long,unsigned long,unsigned long,unsigned long);
int av_usleep(unsigned us){doom_call(35,(us+999)/1000,0,0,0,0);return 0;}
// Used only for non-security decoder bookkeeping. Never advertised as entropy.
uint32_t av_get_random_seed(void){static uint32_t seed=0x73a54b29;seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;}
int av_random_bytes(uint8_t*buf,size_t n){(void)buf;(void)n;return -38;}
// Creation-date metadata is formatted in UTC; no timezone/locale state.
extern int __secs_to_tm(long long,struct tm*);
extern long long __tm_to_secs(const struct tm*);
struct tm*gmtime_r(const time_t*t,struct tm*out){return __secs_to_tm(*t,out)?NULL:out;}
struct tm*localtime_r(const time_t*t,struct tm*out){return gmtime_r(t,out);}
time_t mktime(struct tm*t){return __tm_to_secs(t);}
size_t strftime(char*out,size_t cap,const char*fmt,const struct tm*t){
    size_t n=0;
    while(*fmt){char b[24];unsigned len=0;
        if(*fmt!='%')b[len++]=*fmt++;
        else{++fmt;int v=0,w=2;char c=*fmt?*fmt++:0;
            switch(c){case 'Y':v=t->tm_year+1900;w=4;break;case 'm':v=t->tm_mon+1;break;case 'd':v=t->tm_mday;break;
                case 'H':v=t->tm_hour;break;case 'M':v=t->tm_min;break;case 'S':v=t->tm_sec;break;
                case '%':b[len++]='%';w=0;break;case 'z':b[len++]='+';w=4;break;
                case 'Z':b[len++]='U';b[len++]='T';b[len++]='C';w=0;break;default:return 0;}
            if(w){for(int i=w-1;i>=0;--i){b[len+i]='0'+v%10;v/=10;}len+=w;}}
        if(n+len>=cap)return 0;for(unsigned i=0;i<len;++i)out[n++]=b[i];
    }
    if(!cap)return 0;out[n]=0;return n;
}
