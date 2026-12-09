// Private video runtime, GPL-2.0-or-later. No host libc or Linux syscalls.
#define DOOM_HEAP_BYTES (160*1024*1024)
#define DOOM_HEAP_DYNAMIC
#define fabs unused_doom_fabs
#define atan unused_doom_atan
#include "../doom/runtime.c"
#undef fabs
#undef atan
int*__errno_location(void){return &errno;}
int bcmp(const void*a,const void*b,size_t n){return memcmp(a,b,n);}
long long llabs(long long n){return n<0?-n:n;}
void*memchr(const void*p,int c,size_t n){const unsigned char*s=p;while(n--){if(*s==(unsigned char)c)return(void*)s;++s;}return NULL;}
size_t strspn(const char*s,const char*set){size_t n=0;while(s[n]&&strchr(set,s[n]))++n;return n;}
size_t strcspn(const char*s,const char*set){size_t n=0;while(s[n]&&!strchr(set,s[n]))++n;return n;}
int posix_memalign(void**out,size_t align,size_t size){if(align>16||!align||(align&(align-1)))return EINVAL;*out=malloc(size);return *out?0:ENOMEM;}
int fputs(const char*s,FILE*f){return fwrite(s,1,strlen(s),f)==strlen(s)?0:-1;}
int __xpg_strerror_r(int e,char*s,size_t n){(void)e;const char*text="Video decoder error";if(n<=strlen(text))return 34;strcpy(s,text);return 0;}
extern double pow(double,double);
static unsigned long long number(const char*s,char**end,int base,int*neg){
    const char*start=s;while(isspace(*s))++s;*neg=0;if(*s=='-'||*s=='+')*neg=*s++=='-';
    if((!base||base==16)&&s[0]=='0'&&(s[1]=='x'||s[1]=='X')){base=16;s+=2;}if(!base)base=*s=='0'?8:10;
    if(base<2||base>36){if(end)*end=(char*)start;errno=EINVAL;return 0;}
    unsigned long long v=0;int any=0;
    for(;;){int d=isdigit(*s)?*s-'0':tolower(*s)-'a'+10;if(d<0||d>=base)break;
        if(v>(~0ull-(unsigned)d)/(unsigned)base){v=~0ull;errno=34;}else v=v*base+d;++s;any=1;}
    if(end)*end=(char*)(any?s:start);return v;
}
unsigned long long strtoull(const char*s,char**end,int base){int neg;unsigned long long v=number(s,end,base,&neg);return neg?0-v:v;}
unsigned long strtoul(const char*s,char**end,int base){return strtoull(s,end,base);}
long long strtoll(const char*s,char**end,int base){int neg;unsigned long long v=number(s,end,base,&neg);
    unsigned long long max=neg?1ull<<63:(1ull<<63)-1;if(v>max){errno=34;v=max;}return neg?(long long)(0-v):(long long)v;}
double strtod(const char*s,char**end){
    const char*start=s;while(isspace(*s))++s;int neg=0,any=0;if(*s=='-'||*s=='+')neg=*s++=='-';
    double v=0,scale=1;while(isdigit(*s)){v=v*10+*s++-'0';any=1;}
    if(*s=='.'){++s;while(isdigit(*s)){scale*=.1;v+=(*s++-'0')*scale;any=1;}}
    if(any&&(*s=='e'||*s=='E')){const char*mark=s++;int sign=1,ex=0;if(*s=='-'||*s=='+')sign=*s++=='-'?-1:1;
        if(!isdigit(*s))s=mark;else{while(isdigit(*s)){if(ex<10000)ex=ex*10+*s-'0';++s;}v*=pow(10,sign*ex);}}
    if(end)*end=(char*)(any?s:start);return neg?-v:v;
}
int __isoc99_sscanf(const char*,const char*,...) __attribute__((alias("sscanf")));
