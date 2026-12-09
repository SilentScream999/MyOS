/* WyzarOS Doom runtime. GPL-2.0-or-later. Private to this port, not a libc ABI. */
#include "libc/doom_libc.h"

#ifndef DOOM_RUNTIME_CUSTOM_SYSCALL
long doom_call(unsigned long n,unsigned long a,unsigned long b,unsigned long c,unsigned long d,unsigned long e) {
    register unsigned long r10 __asm__("r10")=d,r8 __asm__("r8")=e;
    long result;
    __asm__ volatile("syscall":"=a"(result):"a"(n),"D"(a),"S"(b),"d"(c),"r"(r10),"r"(r8):"rcx","r11","memory");
    return result;
}
#endif
int errno;
void *memset(void *p,int c,size_t n){unsigned char*d=p;while(n--)*d++=c;return p;}
void *memcpy(void*p,const void*q,size_t n){unsigned char*d=p;const unsigned char*s=q;while(n--)*d++=*s++;return p;}
void *memmove(void*p,const void*q,size_t n){unsigned char*d=p;const unsigned char*s=q;if(d>s&&d<s+n){while(n){--n;d[n]=s[n];}}else memcpy(p,q,n);return p;}
int memcmp(const void*p,const void*q,size_t n){const unsigned char*a=p,*b=q;while(n--){if(*a!=*b)return *a-*b;++a;++b;}return 0;}
size_t strlen(const char*s){size_t n=0;while(s[n])++n;return n;}
char*strcpy(char*d,const char*s){char*r=d;while((*d++=*s++)){}return r;}
char*strncpy(char*d,const char*s,size_t n){size_t i=0;for(;i<n&&s[i];++i)d[i]=s[i];for(;i<n;++i)d[i]=0;return d;}
char*strcat(char*d,const char*s){strcpy(d+strlen(d),s);return d;}
int strcmp(const char*a,const char*b){while(*a&&*a==*b){++a;++b;}return (unsigned char)*a-(unsigned char)*b;}
int strncmp(const char*a,const char*b,size_t n){while(n--){int d=(unsigned char)*a-(unsigned char)*b;if(d||!*a)return d;++a;++b;}return 0;}
int tolower(int c){return c>='A'&&c<='Z'?c+32:c;}
int toupper(int c){return c>='a'&&c<='z'?c-32:c;}
int isspace(int c){return c==' '||(c>='\t'&&c<='\r');}
int isdigit(int c){return c>='0'&&c<='9';}
int isalpha(int c){c=tolower(c);return c>='a'&&c<='z';}
int isalnum(int c){return isalpha(c)||isdigit(c);}
int isprint(int c){return c>=32&&c<=126;}
int strncasecmp(const char*a,const char*b,size_t n){while(n--){int d=tolower((unsigned char)*a)-tolower((unsigned char)*b);if(d||!*a)return d;++a;++b;}return 0;}
int strcasecmp(const char*a,const char*b){return strncasecmp(a,b,(size_t)-1);}
char*strchr(const char*s,int c){do{if((unsigned char)*s==(unsigned char)c)return (char*)s;}while(*s++);return NULL;}
char*strrchr(const char*s,int c){char*r=NULL;do{if((unsigned char)*s==(unsigned char)c)r=(char*)s;}while(*s++);return r;}
char*strstr(const char*s,const char*t){size_t n=strlen(t);for(;*s;++s)if(!strncmp(s,t,n))return(char*)s;return n?NULL:(char*)s;}

/* Bounded reusable arena: loader-owned BSS is reclaimed with the process. */
typedef struct Block { size_t size; struct Block *next; int free; } Block;
#ifndef DOOM_HEAP_BYTES
#define DOOM_HEAP_BYTES (24*1024*1024)
#endif
#ifndef DOOM_HEAP_DYNAMIC
static union { max_align_t alignment; unsigned char bytes[DOOM_HEAP_BYTES]; } heap;
#else
static size_t heap_committed;
#endif
static Block *blocks;
void *doom_heap_base(void){
#ifdef DOOM_HEAP_DYNAMIC
    return blocks;
#else
    return heap.bytes;
#endif
}
void *malloc(size_t n){
    if(!n)n=1;
#ifdef DOOM_HEAP_DYNAMIC
    if(n>DOOM_HEAP_BYTES-32){errno=ENOMEM;return NULL;}
#else
    if(n>sizeof(heap.bytes)-sizeof(Block)-15){errno=ENOMEM;return NULL;}
#endif
    n=(n+15)&~(size_t)15;
#ifndef DOOM_HEAP_DYNAMIC
    if(!blocks){blocks=(Block*)heap.bytes;*blocks=(Block){sizeof(heap.bytes)-32,NULL,1};}
#endif
    for(;;){
    for(Block*b=blocks;b;b=b->next)if(b->free&&b->size>=n){
        if(b->size>=n+48){Block*next=(Block*)((char*)b+32+n);*next=(Block){b->size-n-32,b->next,1};b->next=next;b->size=n;}
        b->free=0;return(char*)b+32;
    }
#ifdef DOOM_HEAP_DYNAMIC
    Block*tail=blocks;while(tail&&tail->next)tail=tail->next;
    size_t needed=n+32;
    if(tail&&tail->free)needed-=tail->size+32;
    size_t bytes=(needed+65535)&~(size_t)65535;
    if(bytes>DOOM_HEAP_BYTES-heap_committed){errno=ENOMEM;return NULL;}
    long address=doom_call(238,bytes,0,0,0,0);
    if(address<=0){errno=ENOMEM;return NULL;}
    Block*added=(Block*)address;*added=(Block){bytes-32,NULL,1};
    if(tail){
        if(tail->free&&(char*)tail+32+tail->size==(char*)added)tail->size+=bytes;
        else tail->next=added;
    }else blocks=added;
    heap_committed+=bytes;
#else
    errno=ENOMEM;return NULL;
#endif
    }
}
void free(void*p){if(!p)return;Block*b=(Block*)((char*)p-32);b->free=1;
    for(b=blocks;b&&b->next;){if(b->free&&b->next->free&&(char*)b+32+b->size==(char*)b->next){b->size+=32+b->next->size;b->next=b->next->next;}else b=b->next;}}
void*calloc(size_t n,size_t s){if(s&&n>(size_t)-1/s)return NULL;void*p=malloc(n*s);if(p)memset(p,0,n*s);return p;}
void*realloc(void*p,size_t n){if(!p)return malloc(n);if(!n){free(p);return NULL;}Block*b=(Block*)((char*)p-32);if(n<=b->size)return p;void*q=malloc(n);if(q){memcpy(q,p,b->size);free(p);}return q;}
char*strdup(const char*s){size_t n=strlen(s)+1;char*p=malloc(n);if(p)memcpy(p,s,n);return p;}
long strtol(const char*s,char**end,int base){
    const char*start=s;while(isspace(*s))++s;int neg=0;if(*s=='-'||*s=='+')neg=*s++=='-';
    if((base==0||base==16)&&s[0]=='0'&&(s[1]=='x'||s[1]=='X')){base=16;s+=2;}if(!base)base=*s=='0'?8:10;
    unsigned long value=0;int any=0;for(;;){int d=isdigit(*s)?*s-'0':tolower(*s)-'a'+10;if(d<0||d>=base)break;value=value*base+d;++s;any=1;}
    if(end)*end=(char*)(any?s:start);return neg?-(long)value:(long)value;
}
int atoi(const char*s){return(int)strtol(s,NULL,10);}
int abs(int v){return v<0?-v:v;}
double atof(const char*s){while(isspace(*s))++s;int neg=*s=='-';if(*s=='-'||*s=='+')++s;double v=0,scale=1;while(isdigit(*s))v=v*10+*s++-'0';if(*s=='.'){++s;while(isdigit(*s)){scale*=.1;v+=(*s++-'0')*scale;}}return neg?-v:v;}
double fabs(double x){return x<0?-x:x;}
/* Used only by Doom's startup table diagnostic, not per-pixel rendering. */
double atan(double x){int neg=x<0;if(neg)x=-x;int inv=x>1;if(inv)x=1/x;int half=x>.414213562373095;if(half)x=(x-1)/(x+1);
    double term=x,sum=x,sq=x*x;for(int i=3;i<49;i+=2){term*=-sq;sum+=term/i;}if(half)sum+=.7853981633974483;if(inv)sum=1.5707963267948966-sum;return neg?-sum:sum;}
char*getenv(const char*s){return !strcmp(s,"HOME")?"/home":NULL;}
int system(const char*s){(void)s;return -1;}
void exit(int code){doom_platform_exit(code);}
void abort(void){doom_log("Doom: runtime assertion failed\n");exit(1);}

/* File handles have a bounded read cache for byte-oriented savegame readers. */
typedef struct { FILE file; unsigned char buffer[4096]; size_t at,count; long base; int writing; } Handle;
static Handle handles[24];
static FILE standard[3]={{0,1,0,0},{1,1,0,0},{2,1,0,0}};
FILE *stdin=&standard[0],*stdout=&standard[1],*stderr=&standard[2];
static Handle*handle(FILE*f){for(unsigned i=0;i<24;++i)if(f==&handles[i].file)return &handles[i];return NULL;}
FILE*fopen(const char*path,const char*mode){
    long flags=mode[0]=='w'?O_WRONLY|O_CREAT:mode[0]=='a'?O_WRONLY|O_CREAT:O_RDONLY;
    long fd=doom_call(2,(unsigned long)path,flags,0644,0,0);if(fd<0){errno=ENOENT;return NULL;}
    if(mode[0]=='w'&&doom_call(77,fd,0,0,0,0)<0){doom_call(3,fd,0,0,0,0);return NULL;}
    if(mode[0]=='a')doom_call(8,fd,0,SEEK_END,0,0);
    for(unsigned i=0;i<24;++i)if(!handles[i].file.used){Handle*h=&handles[i];memset(h,0,sizeof(*h));h->writing=mode[0]!='r';h->file.fd=fd;h->file.used=1;h->base=doom_call(8,fd,0,SEEK_CUR,0,0);return &h->file;}
    doom_call(3,fd,0,0,0,0);return NULL;
}
int fclose(FILE*f){if(!f||!handle(f))return EOF;int result=fflush(f);if(handle(f)->writing&&doom_call(74,f->fd,0,0,0,0)<0)result=EOF;
    if(doom_call(3,f->fd,0,0,0,0)<0)result=EOF;f->used=0;return result;}
int fflush(FILE*f){if(!f)return 0;Handle*h=handle(f);if(h&&h->writing){size_t done=0;
    while(done<h->at){doom_io_service();long n=doom_call(1,f->fd,(unsigned long)(h->buffer+done),h->at-done,0,0);doom_io_service();if(n<=0){f->error=1;break;}done+=n;}
    h->base+=done;h->at-=done;if(h->at)memmove(h->buffer,h->buffer+done,h->at);}
    return f->error?EOF:0;}
long ftell(FILE*f){Handle*h=handle(f);return h?h->base+(long)h->at:-1;}
int fseek(FILE*f,long pos,int whence){Handle*h=handle(f);if(!h)return -1;if(h->writing&&fflush(f))return -1;if(whence==SEEK_CUR){pos+=ftell(f);whence=SEEK_SET;}
    // WAD lump readers often seek repeatedly within the same buffered page.
    // Keep those bytes and the kernel's read-ahead offset synchronized.
    if(!h->writing&&whence==SEEK_SET&&pos>=h->base&&(unsigned long)(pos-h->base)<=h->count){h->at=pos-h->base;f->eof=0;return 0;}
    long r=doom_call(8,f->fd,pos,whence,0,0);if(r<0){f->error=1;return -1;}h->base=r;h->at=h->count=0;f->eof=0;return 0;}
size_t fread(void*p,size_t size,size_t count,FILE*f){
    if(!size||count>(size_t)-1/size)return 0;Handle*h=handle(f);if(!h)return 0;size_t done=0,n=size*count;
    while(done<n){if(h->at==h->count){h->base+=h->at;h->at=h->count=0;
        // A large lump can need many USB reads before the next game tick.
        // Keep PCM fed between bounded cache fills, without reentering file IO.
        doom_io_service();long r=doom_call(0,f->fd,(unsigned long)h->buffer,sizeof(h->buffer),0,0);doom_io_service();
        if(r<=0){if(r<0)f->error=1;else f->eof=1;break;}h->count=r;}
        size_t take=h->count-h->at;if(take>n-done)take=n-done;memcpy((char*)p+done,h->buffer+h->at,take);h->at+=take;done+=take;}
    return done/size;
}
size_t fwrite(const void*p,size_t size,size_t count,FILE*f){
    if(!size||count>(size_t)-1/size)return 0;Handle*h=handle(f);size_t n=size*count,done=0;
    if(h){if(!h->writing){f->error=1;return 0;}
        while(done<n){size_t take=sizeof(h->buffer)-h->at;if(take>n-done)take=n-done;memcpy(h->buffer+h->at,(const char*)p+done,take);h->at+=take;done+=take;
            if(h->at==sizeof(h->buffer)&&fflush(f))break;}return done/size;}
    while(done<n){long r=doom_call(1,f==stderr?1:f->fd,(unsigned long)((const char*)p+done),n-done,0,0);if(r<=0){f->error=1;break;}done+=r;}
    return done/size;
}
int fgetc(FILE*f){unsigned char c;return fread(&c,1,1,f)==1?c:EOF;}
int fputc(int c,FILE*f){unsigned char b=c;return fwrite(&b,1,1,f)==1?b:EOF;}
int feof(FILE*f){return f->eof;}
int ferror(FILE*f){return f->error;}
char*fgets(char*s,int n,FILE*f){int i=0,c;while(i<n-1&&(c=fgetc(f))!=EOF){s[i++]=c;if(c=='\n')break;}s[i]=0;return i?s:NULL;}
int putchar(int c){return fputc(c,stdout);}
int puts(const char*s){fwrite(s,1,strlen(s),stdout);return putchar('\n');}
int remove(const char*s){return doom_call(87,(unsigned long)s,0,0,0,0);}
int rename(const char*a,const char*b){return doom_call(229,3,(unsigned long)a,(unsigned long)b,0,0);}
int mkdir(const char*s,mode_t m){return doom_call(83,(unsigned long)s,m,0,0,0);}
int access(const char*s,int m){(void)m;FILE*f=fopen(s,"rb");if(!f)return -1;fclose(f);return 0;}
int fileno(FILE*f){return f->fd;}
int isatty(int fd){return fd<3;}

typedef struct {char *p;size_t cap,n;} Output;
static void emit(Output*o,char c){if(o->cap&&o->n<o->cap-1)o->p[o->n]=c;++o->n;}
int vsnprintf(char*out,size_t cap,const char*fmt,va_list args){
    Output o={out,cap,0};while(*fmt){if(*fmt!='%'){emit(&o,*fmt++);continue;}++fmt;
        int left=0,zero=0,width=0,precision=-1,longs=0;
        if(*fmt=='-'){left=1;++fmt;}if(*fmt=='0'){zero=1;++fmt;}
        if(*fmt=='*'){width=va_arg(args,int);++fmt;}else while(isdigit(*fmt))width=width*10+*fmt++-'0';
        if(*fmt=='.'){++fmt;precision=0;if(*fmt=='*'){precision=va_arg(args,int);++fmt;}else while(isdigit(*fmt))precision=precision*10+*fmt++-'0';}
        while(*fmt=='l'){++longs;++fmt;}if(*fmt=='z'){longs=1;++fmt;}
        char kind=*fmt?*fmt++:0,buf[96];const char*s=buf;size_t n=0;
        if(kind=='s'){s=va_arg(args,const char*);if(!s)s="(null)";n=strlen(s);if(precision>=0&&n>(size_t)precision)n=precision;}
        else if(kind=='c'){buf[n++]=va_arg(args,int);}
        else if(kind=='%'){buf[n++]='%';}
        else if(kind=='d'||kind=='i'||kind=='u'||kind=='x'||kind=='X'||kind=='o'||kind=='p'){
            unsigned base=kind=='o'?8:kind=='x'||kind=='X'||kind=='p'?16:10;unsigned long long value;int neg=0;
            if(kind=='d'||kind=='i'){long long v=longs>1?va_arg(args,long long):longs?va_arg(args,long):va_arg(args,int);neg=v<0;value=neg?0ull-(unsigned long long)v:(unsigned long long)v;}
            else value=kind=='p'?(uintptr_t)va_arg(args,void*):longs>1?va_arg(args,unsigned long long):longs?va_arg(args,unsigned long):va_arg(args,unsigned);
            char reverse[64];unsigned k=0;do{reverse[k++]=(kind=='X'?"0123456789ABCDEF":"0123456789abcdef")[value%base];value/=base;}while(value);
            if(precision>64)precision=64;while(precision>(int)k)reverse[k++]='0';
            if(neg)buf[n++]='-';if(kind=='p'){buf[n++]='0';buf[n++]='x';}while(k)buf[n++]=reverse[--k];
        }else if(kind=='f'){double v=va_arg(args,double);if(v<0){buf[n++]='-';v=-v;}unsigned long whole=(unsigned long)v;char rev[32];int k=0;do{rev[k++]='0'+whole%10;whole/=10;}while(whole);while(k)buf[n++]=rev[--k];int p=precision<0?6:precision;if(p>12)p=12;if(p){buf[n++]='.';v-=(unsigned long)v;while(p--){v*=10;int d=(int)v;buf[n++]='0'+d;v-=d;}}}
        else{buf[n++]='?';}
        if(width>4096)width=4096;
        if(!left&&zero&&n&&s[0]=='-'){emit(&o,'-');++s;--n;--width;}
        if(!left)while(width>(int)n){emit(&o,zero?'0':' ');--width;}
        for(size_t i=0;i<n;++i)emit(&o,s[i]);if(left)while(width-->(int)n)emit(&o,' ');
    }
    if(cap)out[o.n<cap?o.n:cap-1]=0;return(int)o.n;
}
int snprintf(char*out,size_t n,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=vsnprintf(out,n,fmt,ap);va_end(ap);return r;}
int sprintf(char*out,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=vsnprintf(out,(size_t)-1,fmt,ap);va_end(ap);return r;}
int vfprintf(FILE*f,const char*fmt,va_list ap){char buf[2048];int n=vsnprintf(buf,sizeof(buf),fmt,ap);fwrite(buf,1,(size_t)n<sizeof(buf)?(size_t)n:sizeof(buf)-1,f);return n;}
int fprintf(FILE*f,const char*fmt,...){va_list ap;va_start(ap,fmt);int n=vfprintf(f,fmt,ap);va_end(ap);return n;}
int printf(const char*fmt,...){va_list ap;va_start(ap,fmt);int n=vfprintf(stdout,fmt,ap);va_end(ap);return n;}
int sscanf(const char*s,const char*fmt,...){va_list ap;va_start(ap,fmt);int count=0;
    while(*fmt){if(isspace(*fmt)){while(isspace(*s))++s;++fmt;continue;}if(*fmt!='%'){if(*fmt++!=*s++)break;continue;}++fmt;while(isspace(*s))++s;
        int width=0;while(isdigit(*fmt))width=width*10+*fmt++-'0';if(!width)width=0x7fffffff;char kind=*fmt++;
        if(kind=='s'){char*d=va_arg(ap,char*);int n=0;while(*s&&!isspace(*s)&&n<width)d[n++]=*s++;d[n]=0;if(!n)break;++count;}
        else if(kind=='x'||kind=='o'||kind=='d'||kind=='i'||kind=='u'){char*end;long v=strtol(s,&end,kind=='x'?16:kind=='o'?8:kind=='i'?0:10);if(end==s)break;*va_arg(ap,int*)=(int)v;s=end;++count;}else break;
    }va_end(ap);return count;
}
void doom_log(const char*s){fwrite(s,1,strlen(s),stdout);}
