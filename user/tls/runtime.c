#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <limits.h>
#include "user/tls/crypto_config.h"
#ifndef WYZAR_TLS_HOST
#include "user/native_platform.h"
void* memmove(void* output,const void* input,size_t n){unsigned char* d=output;const unsigned char* s=input;if((uintptr_t)d>(uintptr_t)s){while(n){--n;d[n]=s[n];}}else for(size_t i=0;i<n;++i)d[i]=s[i];return output;}
int memcmp(const void* a,const void* b,size_t n){const unsigned char* x=a,*y=b;for(size_t i=0;i<n;++i)if(x[i]!=y[i])return (int)x[i]-y[i];return 0;}
void* memchr(const void* input,int value,size_t n){const unsigned char* s=input;for(size_t i=0;i<n;++i)if(s[i]==(unsigned char)value)return (void*)(s+i);return NULL;}
size_t strlen(const char* s){size_t n=0;while(s[n])++n;return n;}
int strcmp(const char* a,const char* b){while(*a&&*a==*b){++a;++b;}return (unsigned char)*a-(unsigned char)*b;}
int strncmp(const char* a,const char* b,size_t n){for(size_t i=0;i<n;++i){int d=(unsigned char)a[i]-(unsigned char)b[i];if(d||!a[i])return d;}return 0;}
char* strchr(const char* s,int c){do{if((unsigned char)*s==(unsigned char)c)return (char*)s;}while(*s++);return NULL;}
char* strstr(const char* s,const char* needle){size_t n=strlen(needle);if(!n)return (char*)s;for(;*s;++s)if(!strncmp(s,needle,n))return (char*)s;return NULL;}
__attribute__((noreturn)) void abort(void){native_platform_call(60,1,0,0);for(;;){} }
#endif

typedef struct {char* output;size_t capacity,count;} TlsFormat;
static void emit(TlsFormat* o,char c){if(o->capacity&&o->count<o->capacity-1)o->output[o->count]=c;++o->count;}
static int digit(char c){return c>='0'&&c<='9';}
int wyzar_tls_vsnprintf(char* output,size_t capacity,const char* format,va_list args){
    TlsFormat o={output,capacity,0};int invalid=0;
    while(*format&&!invalid){if(*format!='%'){emit(&o,*format++);continue;}++format;
        int left=0,zero=0,width=0,precision=-1,length=0;
        for(;*format=='-'||*format=='0';++format){if(*format=='-')left=1;else zero=1;}
        if(*format=='*'){width=va_arg(args,int);++format;if(width<0){left=1;width=width==INT_MIN?4096:-width;}}
        else while(digit(*format)){if(width<4096)width=width*10+*format-'0';++format;}
        if(width>4096)width=4096;
        if(*format=='.'){++format;precision=0;if(*format=='*'){precision=va_arg(args,int);++format;}
            else while(digit(*format)){if(precision<4096)precision=precision*10+*format-'0';++format;}}
        while(*format=='l'){++length;++format;}if(*format=='z'){length=1;++format;}
        char kind=*format?*format++:0,buffer[96];const char* text=buffer;size_t n=0;
        if(kind=='s'){text=va_arg(args,const char*);if(!text)text="(null)";while((precision<0||n<(size_t)precision)&&text[n])++n;zero=0;}
        else if(kind=='c')buffer[n++]=(char)va_arg(args,int);
        else if(kind=='%')buffer[n++]='%';
        else if(kind=='d'||kind=='i'||kind=='u'||kind=='x'||kind=='X'||kind=='o'){
            unsigned base=kind=='x'||kind=='X'?16:kind=='o'?8:10;uint64_t value;int negative=0;
            if(kind=='d'||kind=='i'){int64_t v=length>1?va_arg(args,long long):length?va_arg(args,long):va_arg(args,int);negative=v<0;value=negative?0ull-(uint64_t)v:(uint64_t)v;}
            else value=length>1?va_arg(args,unsigned long long):length?va_arg(args,unsigned long):va_arg(args,unsigned);
            char reverse[64];unsigned k=0;if(value||precision!=0)do{reverse[k++]=(kind=='X'?"0123456789ABCDEF":"0123456789abcdef")[value%base];value/=base;}while(value);
            if(precision>64)precision=64;while((int)k<precision)reverse[k++]='0';
            if(negative)buffer[n++]='-';while(k)buffer[n++]=reverse[--k];if(precision>=0)zero=0;
        }else invalid=1;
        if(invalid)break;
        if(!left&&zero&&n&&text[0]=='-'){emit(&o,'-');++text;--n;--width;}
        if(!left)while(width>(int)n){emit(&o,zero?'0':' ');--width;}
        for(size_t i=0;i<n;++i)emit(&o,text[i]);if(left)while(width-->(int)n)emit(&o,' ');
    }
    if(capacity)output[o.count<capacity?o.count:capacity-1]=0;
    return invalid||o.count>INT_MAX?-1:(int)o.count;
}
int wyzar_tls_snprintf(char* output,size_t capacity,const char* format,...){va_list args;va_start(args,format);int result=wyzar_tls_vsnprintf(output,capacity,format,args);va_end(args);return result;}
