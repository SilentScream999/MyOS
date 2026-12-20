// A bounded HTTPS-only session jar for the reader's top-level GETs.
// Exact origins prevent untrusted siblings or shared suffixes setting cookies.
#include <string.h>
#include <strings.h>
#include "services.h"
enum { SLOTS=32, MAX_PAIR=768 };
typedef struct {
    char host[254],path[256],pair[MAX_PAIR];
    uint16_t port,name;
    uint64_t expiry,order;
} Cookie;
static Cookie jar[SLOTS];
static uint64_t sequence;
void cookies_clear(void){memset(jar,0,sizeof(jar));sequence=0;}

static char* trim(char* s){
    while(*s==' '||*s=='\t')++s;
    size_t n=strlen(s);
    while(n&&(s[n-1]==' '||s[n-1]=='\t'))s[--n]=0;
    return s;
}
static int number(const char* s,unsigned n){
    int value=0;
    for(unsigned i=0;i<n;++i){
        if(s[i]<'0'||s[i]>'9')return -1;
        value=value*10+s[i]-'0';
    }
    return value;
}
// IMF-fixdate and the legacy DD-Mon-YYYY variant in UTC. Reject unrecognized dates instead of retaining
// a cookie past a date we could not understand.
static int expires(const char* s,uint64_t* out){
    static const char* months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    static const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(strlen(s)!=29||s[3]!=','||s[4]!=' '||(s[7]!=' '&&s[7]!='-')||s[11]!=s[7]||s[16]!=' '||
       s[19]!=':'||s[22]!=':'||strcmp(s+25," GMT"))return 0;
    int y=number(s+12,4),d=number(s+5,2),h=number(s+17,2),m=number(s+20,2),sec=number(s+23,2);
    int month=0;
    while(month<12&&memcmp(s+8,months[month],3))month++;
    int leap=y%4==0&&(y%100!=0||y%400==0);
    if(y<1601||month==12||d<1||d>days[month]+(month==1&&leap)||h<0||h>=24||m<0||m>=60||sec<0||sec>=60)return 0;
    if(y<1970){*out=0;return 1;}
    int total=(y-1970)*365+(y-1)/4-(y-1)/100+(y-1)/400-477+d-1;
    for(int i=0;i<month;++i)total+=days[i]+(i==1&&leap);
    *out=(uint64_t)total*86400+h*3600+m*60+sec;
    return 1;
}
void cookies_store(const char* host,uint16_t port,const char* target,const char* value,uint64_t now){
    Cookie c={0};
    char buf[1536];
    if(!*host||strlen(host)>=sizeof(c.host)||strlen(value)>=sizeof(buf)||!port)return;
    strcpy(c.host,host);
    c.port=port;
    strcpy(buf,value);
    char* attrs=strchr(buf,';');
    if(attrs)*attrs++=0;
    char* pair=trim(buf);
    char* eq=strchr(pair,'=');
    if(!eq||eq==pair||strlen(pair)>=sizeof(c.pair))return;
    for(char* p=pair;*p;++p){
        if(*p<0x21||*p>0x7e||*p==','||*p=='"'||*p=='\\')return;
        if(p<eq&&strchr("()<>@:/[]?{}",*p))return;
    }
    c.name=eq-pair;
    strcpy(c.pair,pair);
    unsigned dir=1;
    for(unsigned i=1;target[i]&&target[i]!='?';++i)if(target[i]=='/')dir=i;
    if(dir>=sizeof(c.path))return;
    memcpy(c.path,target,dir);
    int secure=0,root=0,age=0,domain=0;
    c.expiry=UINT64_MAX;
    while(attrs){
        char* field=attrs;
        attrs=strchr(field,';');
        if(attrs)*attrs++=0;
        char* arg=strchr(field,'=');
        if(arg)*arg++=0;
        arg=arg?trim(arg):"";
        field=trim(field);
        if(!strcasecmp(field,"Partitioned"))return;
        if(!strcasecmp(field,"Domain")){
            // Validate label boundaries but never widen the jar key. Even
            // parent-domain cookies go only to the exact issuing origin.
            if(domain++)return;
            if(*arg=='.')++arg;
            size_t n=strlen(arg),length=strlen(host);
            if(!n||n>length||*arg=='.'||arg[n-1]=='.'||!strchr(arg,'.')||
               strstr(arg,"..")||strcasecmp(host+length-n,arg)||
               (length>n&&host[length-n-1]!='.')||
               (host[length-1]>='0'&&host[length-1]<='9'))return;
        }
        if(!strcasecmp(field,"Secure"))secure=1;
        if(!strcasecmp(field,"Path")){
            if(*arg!='/'||strlen(arg)>=sizeof(c.path))return;
            strcpy(c.path,arg);root=!strcmp(arg,"/");
        }
        if(!strcasecmp(field,"SameSite")&&!strcasecmp(arg,"Strict"))return;
        if(!strcasecmp(field,"Expires")&&!age&&!expires(arg,&c.expiry))return;
        if(!strcasecmp(field,"Max-Age")){
            int negative=*arg=='-';
            if(negative)arg++;
            if(!*arg)return;
            uint64_t seconds=0;
            while(*arg){
                if(*arg<'0'||*arg>'9')return;
                if(seconds<34560000)seconds=seconds*10+(*arg-'0');
                arg++;
            }
            if(seconds>34560000)seconds=34560000;
            age=1;c.expiry=negative?0:now+seconds;
        }
    }
    if(!strncmp(pair,"__Host-",7)&&(!root||!secure||domain))return;
    if(!strncmp(pair,"__Secure-",9)&&!secure)return;
    Cookie* slot=jar;
    for(unsigned i=0;i<SLOTS;++i){
        Cookie* e=jar+i;
        if(e->expiry<=now)memset(e,0,sizeof(*e));
        if(e->order&&port==e->port&&!strcasecmp(host,e->host)&&!strcmp(c.path,e->path)&&
            e->name==c.name&&!memcmp(c.pair,e->pair,c.name)){
            if(c.expiry<=now)memset(e,0,sizeof(*e));
            else{c.order=e->order;*e=c;}
            return;
        }
        if(e->order<slot->order)slot=e;
    }
    if(c.expiry>now){c.order=++sequence;*slot=c;}
}
unsigned cookies_get(const char* host,uint16_t port,const char* target,uint64_t now,char* out,unsigned cap){
    if(!cap)return 0;
    out[0]=0;
    Cookie* sorted[SLOTS];
    unsigned count=0,used=0;
    for(unsigned i=0;i<SLOTS;++i){
        Cookie* e=jar+i;
        if(!e->order||e->expiry<=now||port!=e->port||strcasecmp(host,e->host))continue;
        unsigned n=strlen(e->path);
        if(strncmp(e->path,target,n)||(e->path[n-1]!='/'&&target[n]&&target[n]!='/'&&target[n]!='?'))continue;
        unsigned j=count++;
        while(j){
            Cookie* prev=sorted[j-1];
            unsigned len=strlen(prev->path);
            if(len>n||(len==n&&prev->order<e->order))break;
            sorted[j]=prev;--j;
        }
        sorted[j]=e;
    }
    for(unsigned i=0;i<count;++i){
        unsigned n=strlen(sorted[i]->pair);
        if(used+n+(used?2:0)>=cap)break;
        if(used){out[used++]=';';out[used++]=' ';}
        memcpy(out+used,sorted[i]->pair,n);used+=n;
    }
    out[used]=0;
    return used;
}

// Private v1 profile layout (x86-64). Only import authenticated bytes.
// Never serialize a session cookie, a stale record, or an expired value.
_Static_assert(sizeof(jar)==COOKIE_SNAPSHOT_BYTES,"profile ABI changed");
void cookies_export(void* bytes,uint64_t now){
    memset(bytes,0,sizeof(jar));
    for(unsigned i=0;i<SLOTS;++i){
        const Cookie* c=jar+i;
        if(c->order&&c->expiry>now&&c->expiry!=UINT64_MAX)
            memcpy((char*)bytes+i*sizeof(Cookie),c,sizeof(Cookie));
    }
}
int cookies_import(const void* bytes,uint64_t now){
    Cookie c;
    for(unsigned i=0;i<SLOTS;++i){
        memcpy(&c,(const char*)bytes+i*sizeof(c),sizeof(c));
        if(!c.order)continue;
        if(!c.port||!c.host[0]||c.host[sizeof(c.host)-1]||c.path[0]!='/'||
           c.path[sizeof(c.path)-1]||c.pair[sizeof(c.pair)-1]||
           !c.name||c.name>=sizeof(c.pair)||c.pair[c.name]!='='||
           c.expiry==UINT64_MAX||c.order==UINT64_MAX)return 0;
        for(const char* p=c.pair;*p;++p)if(*p<33||*p>126)return 0;
    }
    cookies_clear();
    for(unsigned i=0;i<SLOTS;++i){
        memcpy(&c,(const char*)bytes+i*sizeof(c),sizeof(c));
        if(!c.order||c.expiry<=now)continue;
        jar[i]=c;
        if(c.order>sequence)sequence=c.order;
    }
    return 1;
}
