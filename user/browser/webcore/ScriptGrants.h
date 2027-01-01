#pragma once
#include "user/tls/http.h"
namespace WebFrame {
// This is a second gate after WebCore CSP. It only records literal URLs
// from a deliberately small subset of verified HTML and policy syntax.
// No worker-provided claim about a nonce or initiator is trusted.
struct TypedQuery {
    char data[129]{};
    unsigned size{};
    bool invalid{},selected{};
    void key(unsigned c){
        if(c==3){selected=true;return;}
        if(c==13)return;
        if(selected){*this={};}
        if(c==8){if(size)data[--size]=0;return;}
        if(c<32||c>126||size>=128){invalid=true;return;}
        data[size++]=char(c);
    }
    bool url(const char* value,char* out,unsigned capacity) const{
        if(invalid||!size||!native_https::equalBytes(data,size,value))return false;
        constexpr char prefix[]="https://www.youtube.com/results?search_query=";
        if(capacity<sizeof(prefix)+3*size)return false;
        for(auto c:prefix)if(c)*out++=c;
        constexpr char hex[]="0123456789ABCDEF";
        for(unsigned i=0;i<size;++i){
            unsigned c=data[i];
            if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.')
                *out++=c;
            else{*out++='%';*out++=hex[c>>4];*out++=hex[c&15];}
        }
        *out=0;
        return true;
    }
};
struct ScriptGrants {
    static constexpr unsigned capacity=12;
    unsigned count=0;
    char urls[capacity][384]{};
    static bool token(char c){
        return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_';
    }
    static bool space(char c){return c==' '||c=='\t'||c=='\r'||c=='\n'||c=='\f';}
    static bool consume(const char*& p,const char* end,const char* literal){
        auto q=p;
        while(*literal){if(q==end||*q++!=*literal++)return false;}
        p=q;return true;
    }
    static bool readPolicy(const char* s,const char*& nonce,unsigned& n){
        auto end=s;while(*end)++end;
        bool types=false,policy=false;
        for(unsigned i=0;i<2;++i){
            if(i&&!consume(s,end,","))return false;
            if(consume(s,end,"require-trusted-types-for 'script'")){
                if(types)return false;
                types=true;
            }else{
                if(policy||!consume(s,end,"base-uri 'self';object-src 'none';script-src 'report-sample' 'nonce-"))return false;
                policy=true;nonce=s;
                while(s!=end&&(token(*s)||*s=='+'||*s=='/'))++s;
                n=s-nonce;
                if(n<20||n>64||!consume(s,end,"' 'unsafe-inline' 'strict-dynamic' https: http: 'unsafe-eval'"))return false;
                if(consume(s,end,";report-uri https://")){
                    while(s!=end&&(token(*s)||*s=='/'||*s=='.'))++s;
                }
            }
        }
        return s==end&&types&&policy;
    }
    static bool path(const char* url){
        // Static script paths only. No query, escape, fragment or dot segment.
        auto p=url;
        while(*p){
            if(!token(*p)&&*p!='.'&&*p!='/'&&*p!='=')return false;
            if(*p=='/'&&(p[1]=='.'||p[1]=='/'))return false;
            ++p;
        }
        return (p-url>3&&native_https::equalBytes(p-3,3,".js"))||
            (p-url>8&&native_https::equalBytes(p-7,7,"/m=base"));
    }
    char release[384]{},style[384]{};
    bool booted=false;
    unsigned modules=0;
    static bool span(const char*& p,const char* end,const char*& start,bool dots=false){
        start=p;
        while(p!=end&&(token(*p)||(dots&&*p=='.')))++p;
        return p!=start;
    }
    // Bind module requests to the exact version, active module set and
    // resource signature of a delivered nonce-authorized base script.
    static bool compatible(const char* base,const char* url){
        const char* a=base;while(*a)++a;
        const char* b=url;while(*b)++b;
        if(b-url>=512)return false;
        constexpr char root[]="https://www.youtube.com/s/_/ytmainappweb/_/js/k=ytmainappweb.";
        if(!consume(base,a,root)||!consume(url,b,root))return false;
        auto exact=[&](bool dots){
            const char* start;
            if(!span(base,a,start,dots)||b-url<base-start)return false;
            while(start!=base)if(*start++!=*url++)return false;
            return true;
        };
        if(!exact(true)||!consume(base,a,"/am=")||!consume(url,b,"/am=")||!exact(false))return false;
        if(!consume(base,a,"/d=1/rs="))return false;
        if(!consume(url,b,"/d=0/")&&!consume(url,b,"/d=1/"))return false;
        if(!consume(url,b,"exm=base/ed=1/rs=")||!exact(false)||
            !consume(base,a,"/m=base")||base!=a)return false;
        if(!consume(url,b,"/m="))return false;
        return native_https::equalBytes(url,b-url,"late,app")||
            native_https::equalBytes(url,b-url,"app")||native_https::equalBytes(url,b-url,"late");
    }
    void delivered(const char* url){
        if(release[0]&&native_https::equalBytes(url,bytes(url),release))booted=true;
    }
    static unsigned bytes(const char* s){unsigned n=0;while(s[n])++n;return n;}
    bool isStyle(const char* url) const{
        return count&&style[0]&&native_https::equalBytes(url,bytes(url),style);
    }
    bool add(const char* tag,const char* end,const native_https::Url& origin,const char* nonce,unsigned n){
        using namespace native_https;
        if(!consume(tag,end,"<script "))return true;
        // Some bundlers give their entry point a literal id and name.
        if(consume(tag,end,"id=\"")){
            while(tag<end&&token(*tag))++tag;
            if(!consume(tag,end,"\" name=\""))return true;
            while(tag<end&&(token(*tag)||*tag=='/'))++tag;
            if(!consume(tag,end,"\" "))return true;
        }
        if(!consume(tag,end,"src=\""))return true;
        auto start=tag;
        while(tag<end&&*tag!='"')++tag;
        unsigned len=tag-start;
        if(len>=sizeof(urls[0])||!consume(tag,end,"\" nonce=\"")||unsigned(end-tag)<n)return true;
        for(unsigned i=0;i<n;++i)if(*tag++!=nonce[i])return true;
        if(!consume(tag,end,"\">")||tag!=end)return true;
        if(count==capacity)return false;
        auto& candidate=urls[count];
        copy(candidate,sizeof(candidate),start,len);
        Url parsed;
        if(!parsed.parse(candidate)||parsed.port!=origin.port||!path(parsed.target))return true;
        unsigned h=0;while(parsed.host[h])++h;
        if(!equalBytes(parsed.host,h,origin.host))return true;
        if(len>=7&&equalBytes(candidate+len-7,7,"/m=base"))copy(release,sizeof(release),candidate,len);
        ++count;
        return true;
    }
    bool scan(const char* p,unsigned length,const native_https::Url& origin,const char* policy){
        using namespace native_https;
        const char* nonce=nullptr;unsigned n=0;
        if(!readPolicy(policy,nonce,n))return false;
        auto end=p+length;
        unsigned tags=0;
        while(p<end){
            if(*p++!='<')continue;
            if(p==end||++tags>16384)return false;
            auto start=p-1;
            if(consume(p,end,"!doctype html>")||consume(p,end,"!DOCTYPE html>"))continue;
            if(*p=='!'||*p=='?')return false;
            if(*p=='/')++p;
            auto name=p;
            while(p!=end&&(token(*p)||*p==':'))++p;
            if(name==p||p==end||(!space(*p)&&*p!='>'&&*p!='/'))return false;
            auto named=[&](const char* t){return equal(name,p-name,t);};
            if(named("template")||named("noscript")||named("xmp")||named("math")||named("plaintext")||
               named("noembed")||named("noframes")||named("textarea")||named("base"))return false;
            const char* close=named("script")?"</script>":named("style")?"</style>":named("iframe")?"</iframe>":
                named("title")?"</title>":named("svg")?"</svg>":nullptr;
            char quote=0;
            while(p<end){
                char c=*p++;
                if(c=='<'||!c)return false;
                if(quote){if(c==quote)quote=0;}
                else if(c=='"'||c=='\'')quote=c;
                else if(c=='>')break;
            }
            if(p[-1]!='>'||quote)return false;
            if(!close){
                auto q=start;
                if(consume(q,p,"<link rel=\"stylesheet\" href=\"")){
                    auto begin=q;
                    if(consume(q,p,"https://www.youtube.com/s/_/ytmainappweb/_/ss/k=ytmainappweb.")){
                        // readPolicy accepts neither style-src nor default-src.
                        // A stylesheet nonce is independent of the script nonce.
                        const char* part;
                        if(span(q,p,part,true)&&consume(q,p,"/am=")&&span(q,p,part)&&
                            consume(q,p,"/d=0/rs=")&&span(q,p,part)){
                            unsigned size=q-begin;
                            if(size<sizeof(style)&&consume(q,p,"\" nonce=\"")){
                                const char* value=q;
                                while(q<p&&(token(*q)||*q=='+'||*q=='/'))++q;
                                if(q-value>=16&&q-value<=64&&consume(q,p,"\">")&&q==p)
                                    copy(style,sizeof(style),begin,size);
                            }
                        }
                    }
                }
                continue;
            }
            auto content=p;
            while(p<end){
                auto q=p;
                if(consume(q,end,close)){
                    if(p==content&&!add(start,content,origin,nonce,n))return false;
                    p=q;break;
                }
                if(consume(q,end,"<!--"))return false;
                ++p;
            }
        }
        return count!=0;
    }
    // Exact anonymous still-image URLs in the original HTTPS document.
    // The worker cannot choose a query, an alternate host or a media path.
    // Variable-length records fit in the same 8 KiB as the old 32
    // fixed rows. Only byte-for-byte matches of document URLs qualify.
    static constexpr unsigned maxThumbs=96, thumbBytes=256;
    // Strip only the two fixed HTTPS prefixes. Tag the record in the
    // offset's high bit so an identical suffix cannot change origins.
    static constexpr uint16_t avatarTag=0x8000;
    static constexpr uint16_t noSelector=0xffff;
    struct Still { uint16_t path,selector; };
    Still thumbOffset[maxThumbs]{};
    char thumbs[8192-sizeof(thumbOffset)]{};
    uint16_t thumbCount=0,thumbUsed=0;
    unsigned starts=0,icons=0,stillReserved=0,scheduledPolls=0;
    bool scheduleSoon(){
        if(scheduledPolls>=96)return false;
        ++scheduledPolls;
        return true;
    }
    static constexpr unsigned stillBytes=128*1024,avatarBytes=32*1024,portraitBytes=144*1024;
    static constexpr unsigned stillTotal=3*1024*1024,stillStarts=40;
    // Reserve full response limits before either lane opens. Cancelled
    // and invalid transfers keep the entire charge. A completed, checked
    // response may release unused capacity once, retaining the larger
    // of the wire and decoded lengths and the nonrenewable start count.
    static unsigned stillLimit(const char* url){
        const auto* p=url;
        const auto* end=p+bytes(p);
        if(consume(p,end,"https://yt3.ggpht.com/"))return avatarBytes;
        const char* id;
        if(consume(p,end,"https://i.ytimg.com/vi/") && span(p,end,id) && p-id==11 &&
           consume(p,end,"/oar2.jpg?sqp="))return portraitBytes;
        return stillBytes;
    }
    static bool stillResponse(const native_https::Response& r,unsigned held,unsigned length){
        using native_https::Response;
        if(r.status!=200 || !length || length>held)return false;
        if(length>stillBytes)return held==portraitBytes && r.media==Response::Jpeg &&
            !r.gzip && r.known_length && r.content_length==length;
        return r.media==Response::Jpeg || r.media==Response::Png || r.media==Response::WebP;
    }
    bool startStill(const char* url){
        unsigned size=stillLimit(url);
        if(starts>=stillStarts||size>stillTotal-stillReserved)return false;
        stillReserved+=size;
        ++starts;
        return true;
    }
    bool finishStill(unsigned& held,unsigned wire,unsigned decoded){
        unsigned cap=held;
        held=0;
        if((cap!=avatarBytes && cap!=stillBytes && cap!=portraitBytes) || cap>stillReserved ||
            !wire || wire>cap || !decoded || decoded>cap)return false;
        stillReserved-=cap-(wire>decoded?wire:decoded);
        return true;
    }
    static bool avatar(const char*& p,const char* end){
        // A scheme-relative avatar on the HTTPS origin also resolves to HTTPS.
        if(!consume(p,end,"https://yt3.ggpht.com/")&&!consume(p,end,"//yt3.ggpht.com/"))return false;
        consume(p,end,"ytc/");
        const char* name;
        if(!span(p,end,name)||p-name<32||p-name>160)return false;
        if(!consume(p,end,"=s68")&&!consume(p,end,"=s88")&&!consume(p,end,"=s176")&&
           !consume(p,end,"=s240")&&!consume(p,end,"=s136")&&!consume(p,end,"=s48"))return false;
        if(!consume(p,end,"-c-k-c0x00ffffff-no-rj"))return false;
        consume(p,end,"-mo");
        return p<end&&*p=='"';
    }
    static const char* suffix(const char* url,unsigned length,uint16_t& tag){
        const auto* p=url;
        if(consume(p,url+length,"https://i.ytimg.com/vi/")){tag=0;return p;}
        if(consume(p,url+length,"https://yt3.ggpht.com/")){tag=avatarTag;return p;}
        return nullptr;
    }
    // Many distinct thumbnails share an exact "?sqp=..." component.
    // Each record binds a single origin, path, selector and signed tail.
    // Never match individual pieces against different records.
    struct Parts {
        unsigned front,last;
        Parts(const char* tail,unsigned n){
            front=0;
            while(front<n&&tail[front]!='?')++front;
            last=front;
            while(last<n&&tail[last]!='&')++last;
        }
    };
    bool containsSuffix(const char* tail,unsigned n,uint16_t tag) const {
        Parts parts(tail,n);
        for(unsigned i=0;i<thumbCount;++i){
            auto record=thumbOffset[i];
            const char* path=thumbs+(record.path&~avatarTag);
            if((record.path&avatarTag)!=tag || !native_https::equalBytes(tail,parts.front,path))continue;
            if(record.selector==noSelector){
                if(parts.front==n)return true;
                continue;
            }
            if(parts.last<n && native_https::equalBytes(tail+parts.front,parts.last-parts.front,thumbs+record.selector) &&
                native_https::equalBytes(tail+parts.last,n-parts.last,path+parts.front+1))return true;
        }
        return false;
    }
    bool remember(const char* tail,unsigned n,uint16_t tag){
        if(thumbCount>=maxThumbs || containsSuffix(tail,n,tag))return false;
        Parts parts(tail,n);
        unsigned middle=parts.last-parts.front;
        uint16_t selector=noSelector;
        if(middle){
            if(parts.last==n)return false;
            for(unsigned i=0;i<thumbCount;++i){
                auto at=thumbOffset[i].selector;
                if(at!=noSelector&&native_https::equalBytes(tail+parts.front,middle,thumbs+at)){
                    selector=at;
                    break;
                }
            }
        }
        unsigned need=parts.front+1;
        if(middle)need+=n-parts.last+1+(selector==noSelector?middle+1:0);
        if(need>sizeof(thumbs)-thumbUsed)return false;
        auto store=[&](unsigned begin,unsigned end){
            uint16_t offset=thumbUsed;
            for(unsigned i=begin;i<end;++i)thumbs[thumbUsed++]=tail[i];
            thumbs[thumbUsed++]=0;
            return offset;
        };
        uint16_t path=store(0,parts.front);
        if(middle){
            store(parts.last,n);
            if(selector==noSelector)selector=store(parts.front,parts.last);
        }
        thumbOffset[thumbCount++]={uint16_t(tag|path),selector};
        return true;
    }
    void images(const char* p,const char* end){
        // Repeated references to the same normalized URL share one slot.
        unsigned heads=0,shorts=0,chapters=0,examined=0;
        char candidate[thumbBytes];
        auto unique=[&](){
            uint16_t tag;
            const unsigned full=bytes(candidate);
            auto* tail=suffix(candidate,full,tag);
            if(!tail)return false;
            return remember(tail,full-(tail-candidate),tag);
        };
        while(p<end&&thumbCount<maxThumbs&&examined<256){
            if(*p++!='"')continue;
            auto begin=p;
            if(heads<18&&avatar(p,end)){
                auto dest=candidate;
                if(*begin=='/'){
                    for(char c:"https:")if(c)*dest++=c;
                }
                // Grammar bounds the host, token and fixed suffix to under 232 bytes.
                while(begin<p)*dest++=*begin++;
                *dest=0;
                ++examined; if(unique())++heads;
                continue;
            }
            p=begin;
            if(!consume(p,end,"https://i.ytimg.com/vi/"))continue;
            const char* id;
            if(!span(p,end,id)||p-id!=11)continue;
            bool portrait=consume(p,end,"/oar2.jpg")||consume(p,end,"/oardefault.jpg")||
                consume(p,end,"/sardefault.jpg");
            if(portrait&&shorts>=52)continue;
            // At most two timeline stills so chapter lists cannot
            // displace the next results. No dynamic path generation.
            bool chapter=consume(p,end,"/hqdefault_");
            if(chapter){
                auto digits=p;
                while(p<end&&*p>='0'&&*p<='9')++p;
                if(chapters>=2||p==digits||p-digits>9||!consume(p,end,".jpg"))continue;
            }
            if(!portrait&&!chapter&&!consume(p,end,"/hq720.jpg")&&!consume(p,end,"/hqdefault.jpg")&&
               !consume(p,end,"/mqdefault.jpg")&&!consume(p,end,"/sddefault.jpg"))continue;
            auto first=p,tail=p;
            if(consume(p,end,"?sqp=")){
                const char* query;
                if(!span(p,end,query))continue;
                if(p<end&&*p=='=')++p;
                if(p<end&&*p=='=')++p;
                first=p;
                if(!consume(p,end,"\\u0026")&&!consume(p,end,"&"))continue;
                tail=p;
                if(!consume(p,end,"rs=")||!span(p,end,query))continue;
            }
            if(p==end||*p!='"'||p-begin>=thumbBytes)continue;
            auto out=candidate;
            while(begin<first)*out++=*begin++;
            if(tail!=first)*out++='&';
            while(tail<p)*out++=*tail++;
            *out=0;
            ++examined;
            if(unique()){
                if(portrait)++shorts;
                if(chapter)++chapters;
            }
        }
    }
    bool thumbnail(const char* url) const {
        if(!count||!booted||!thumbCount)return false;
        unsigned n=bytes(url);
        if(!n||n>=thumbBytes)return false;
        uint16_t tag;
        auto* tail=suffix(url,n,tag);
        return tail&&containsSuffix(tail,n-(tail-url),tag);
    }
    void capture(const char* data,unsigned size,const char* address,const char* policy){
        *this={};
        native_https::Url origin;
        if(!origin.parse(address))return;
#ifdef WYZAR_ASSET_TEST_PORT
        if(!(origin.literal&&origin.address==0x0a000202&&origin.port==WYZAR_ASSET_TEST_PORT))
#endif
        if(origin.literal||origin.port!=443)return;
        if(!scan(data,size,origin,policy))count=0;
        if(count&&release[0]&&native_https::equalBytes(origin.host,bytes(origin.host),"www.youtube.com"))
            images(data,data+size);
    }
    bool take(const char* url){
        unsigned len=0;while(url[len])++len;
        if(!len)return false;
        if(booted&&modules<2&&compatible(release,url)){++modules;return true;}
        for(unsigned i=0;i<count;++i){
            if(native_https::equalBytes(url,len,urls[i])){
                urls[i][0]=0;return true;
            }
        }
        return false;
    }
};
}
