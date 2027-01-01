#ifndef WYZAR_TLS_HTTP_H
#define WYZAR_TLS_HTTP_H
#include <stdint.h>
#include <stddef.h>

namespace native_https {
constexpr uint64_t DownloadLimit=64ull*1024*1024;
inline char lower(char c){return c>='A'&&c<='Z'?c+32:c;}
inline bool equal(const char* a,size_t n,const char* b){size_t i=0;while(b[i]){if(i==n||lower(a[i])!=b[i])return false;++i;}return i==n;}
inline bool equalBytes(const char* a,size_t n,const char* b){size_t i=0;while(b[i]){if(i==n||a[i]!=b[i])return false;++i;}return i==n;}
inline bool copy(char* output,size_t capacity,const char* input,size_t n){if(n>=capacity)return false;for(size_t i=0;i<n;++i)output[i]=input[i];output[n]=0;return true;}
inline int hex(char c){if(c>='0'&&c<='9')return c-'0';c=lower(c);return c>='a'&&c<='f'?c-'a'+10:-1;}
// Conservative IPv4 destinations for anonymous third-party embeds.
constexpr bool publicAssetAddress(uint32_t ip){
    unsigned a=ip>>24,b=(ip>>16)&255,c=(ip>>8)&255;
    return a && a!=10 && a!=127 && a<224 && !(a==100 && b>=64 && b<=127)
        && !(a==169 && b==254) && !(a==172 && b>=16 && b<=31)
        && !(a==192 && (b==168 || (b==0 && (c==0 || c==2)) || (b==88 && c==99)))
        && !(a==198 && (b==18 || b==19 || (b==51 && c==100)))
        && !(a==203 && b==0 && c==113);
}
struct Url {
    char host[254]{},target[2049]{};uint16_t port=443;uint32_t address=0;bool literal=false;
    bool parse(const char* input){
        *this={};port=443;if(!input)return false;size_t length=0;
        for(;input[length];++length)if(length>=2048||(unsigned char)input[length]<=32||(unsigned char)input[length]>=127||input[length]=='\\')return false;
        if(length<9||!equal(input,8,"https://"))return false;
        size_t end=8;while(end<length&&input[end]!='/'&&input[end]!='?'&&input[end]!='#')++end;
        size_t colon=end;for(size_t i=8;i<end;++i){if(input[i]=='@'||input[i]=='['||input[i]==']')return false;if(input[i]==':'){if(colon!=end)return false;colon=i;}}
        size_t host_end=colon;if(host_end==8||!copy(host,sizeof(host),input+8,host_end-8))return false;
        unsigned label=0;bool numeric=true;
        for(size_t i=0;host[i];++i){char c=host[i]=lower(host[i]);numeric&=(c>='0'&&c<='9')||c=='.';
            if(c=='.'){if(!label||host[i-1]=='-')return false;label=0;}
            else{if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-')||(!label&&c=='-')||++label>63)return false;}}
        if(!label||host[host_end-9]=='-')return false;
        if(numeric){const char* p=host;uint32_t ip=0;
            for(unsigned group=0;group<4;++group){unsigned value=0,digits=0;const char* first=p;
                while(*p>='0'&&*p<='9'){value=value*10+*p++-'0';if(++digits>3||value>255)return false;}
                if(!digits||(digits>1&&*first=='0')||(group<3?*p++!='.':*p!=0))return false;ip=(ip<<8)|value;}
            address=ip;literal=true;}
        if(colon<end){unsigned value=0;if(colon+1==end)return false;
            for(size_t i=colon+1;i<end;++i){if(input[i]<'0'||input[i]>'9')return false;value=value*10+input[i]-'0';if(value>65535)return false;}
            if(!value)return false;port=(uint16_t)value;}
        size_t fragment=end;while(fragment<length&&input[fragment]!='#')++fragment;
        size_t at=0;if(end==fragment||input[end]!='/')target[at++]='/';
        if(!copy(target+at,sizeof(target)-at,input+end,fragment-end))return false;
        for(size_t i=0;target[i];++i)if(target[i]=='%'){if(!target[i+1]||!target[i+2]||hex(target[i+1])<0||hex(target[i+2])<0)return false;i+=2;}
        return true;
    }
};
// Resolve an HTTPS reference against a validated base. Keep escaped path
// bytes opaque, strip fragments and reject userinfo and other schemes.
inline bool resolve(const Url& base,const char* ref,char (&out)[2049]){
    if(!ref)return false;
    unsigned n=0;
    while(ref[n]&&ref[n]!='#'){if(n==2048)return false;++n;}
    unsigned used=0;
    auto append=[&](const char* p,unsigned len){
        if(len>2048-used)return false;
        for(unsigned i=0;i<len;++i)out[used++]=p[i];
        out[used]=0;return true;
    };
    unsigned scheme=0;
    while(scheme<n&&ref[scheme]!='/'&&ref[scheme]!='?'&&ref[scheme]!=':')++scheme;
    if(scheme<n&&ref[scheme]==':'){
        if(!append(ref,n))return false;
    }else if(n>=2&&ref[0]=='/'&&ref[1]=='/'){
        if(!append("https:",6)||!append(ref,n))return false;
    }else{
        unsigned host=0;while(base.host[host])++host;
        if(!append("https://",8)||!append(base.host,host))return false;
        if(base.port!=443){
            char digits[6];unsigned at=6,port=base.port;
            do{digits[--at]='0'+port%10;port/=10;}while(port);
            digits[--at]=':';
            if(!append(digits+at,6-at))return false;
        }
        if(!n||ref[0]!='/'){
            unsigned prefix=0;
            while(base.target[prefix]&&(!n||base.target[prefix]!='?'))++prefix;
            if(n&&ref[0]!='?')while(prefix&&base.target[prefix-1]!='/')--prefix;
            if(!append(base.target,prefix))return false;
        }
        if(!append(ref,n))return false;
    }
    Url check;
    if(!check.parse(out))return false;
    unsigned root=8;while(root<used&&out[root]!='/'&&out[root]!='?')++root;
    if(root==used||out[root]=='?')return true;
    unsigned write=root+1,read=write;
    while(read<used&&out[read]!='?'){
        unsigned first=read;
        while(read<used&&out[read]!='/'&&out[read]!='?')++read;
        bool slash=read<used&&out[read]=='/';
        if(read-first==2&&out[first]=='.'&&out[first+1]=='.'){
            if(write>root+1)--write;
            while(write>root+1&&out[write-1]!='/')--write;
        }else if(!(read-first==1&&out[first]=='.')){
            for(unsigned i=first;i<read;++i)out[write++]=out[i];
            if(slash)out[write++]='/';
        }
        if(slash)++read;
    }
    while(read<=used)out[write++]=out[read++];
    return true;
}
struct Response {
    enum Media {Missing,Html,Text,Png,Jpeg,WebP,Css,Javascript,Json,Binary,Svg,Other};
    // Only for top-level display. JSON remains distinct for fetch and XHR.
    bool inertDocument()const{return media==Text||media==Json;}
    bool image()const{return media==Png||media==Jpeg||media==WebP;}
    int (*validate)(const char*,unsigned,unsigned,int,int,uint64_t)=nullptr;
    unsigned policyOffset=0,policyLength=0;
    unsigned retrySeconds=0,avType=0;
    const char* expectedOrigin=nullptr;
    bool originSeen=false,publicRead=false;
    const char* frameRestriction=nullptr;
    bool requireCorp=false,crossOriginResource=false;
    bool allow_gzip=false,gzip=false,content_policy=false,allowRateLimitPage=false,allowFrameError=false;
    Media media=Missing;
    enum State {Headers,Fixed,UntilClose,ChunkSize,ChunkData,ChunkEnd,Trailers,Done,Failed};
    State state=Headers;char header[32768]{},line[1024]{},location[2049]{};
    unsigned header_used=0,line_used=0,headers=0,trailer_bytes=0;bool cr=false,chunk_cr=false,chunk_lf=false;
    unsigned informational=0;
    unsigned status=0;uint64_t received=0,remaining=0,content_length=0;bool known_length=false,redirect=false;
    const char* error=nullptr;
    bool fail(const char* reason){state=Failed;error=reason;return false;}
    static bool token(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='!'||c=='#'||c=='$'||c=='%'||c=='&'||c=='\''||c=='*'||c=='+'||c=='-'||c=='.'||c=='^'||c=='_'||c=='`'||c=='|'||c=='~';}
    bool parse_headers(){
        bool retrySeen=false;
        unsigned end=0;while(end+1<header_used&&!(header[end]=='\r'&&header[end+1]=='\n'))++end;
        if(end<13||(!equal(header,8,"http/1.1")&&!equal(header,8,"http/1.0"))||header[8]!=' '||header[12]!=' ')return fail("Invalid HTTP status line");
        for(unsigned i=9;i<12;++i){if(header[i]<'0'||header[i]>'9')return fail("Invalid HTTP status");status=status*10+header[i]-'0';}
        // An HTTP/1.1 interim message has no body. Only the final response
        // may supply cookies, policy, CORS grants, metadata or a redirect.
        bool interim=status>=100&&status<200;
        if(interim){
            if(status==101)return fail("HTTP protocol upgrades are unsupported");
            if(header[7]!='1'||++informational>8)return fail("Invalid or excessive interim responses");
        }
        bool corpSeen=false,coepSeen=false;
        bool transfer=false,encoding=false,located=false;unsigned at=end+2;
        while(at+2<header_used){end=at;while(end+1<header_used&&!(header[end]=='\r'&&header[end+1]=='\n'))++end;if(end==at)break;
            if(++headers>128)return fail("Too many HTTP headers");unsigned colon=at;
            while(colon<end&&token(header[colon]))++colon;
            if(colon==at||colon==end||header[colon]!=':')return fail("Invalid HTTP header");
            unsigned first=colon+1,last=end;while(first<last&&(header[first]==' '||header[first]=='\t'))++first;
            while(last>first&&(header[last-1]==' '||header[last-1]=='\t'))--last;
            const char* value=header+first;unsigned n=last-first;
            if(interim){
                if(equal(header+at,colon-at,"content-length")||equal(header+at,colon-at,"transfer-encoding"))
                    return fail("Invalid interim body framing");
                at=end+2;
                continue;
            }
            // Numeric Retry-After is a display hint only. Never schedule a
            // new request or show arbitrary server text in browser chrome.
            if(status==429&&equal(header+at,colon-at,"retry-after")){
                unsigned seconds=0;
                if(!retrySeen&&n<=9){
                    for(unsigned i=0;i<n;++i){
                        if(value[i]<'0'||value[i]>'9'){seconds=0;break;}
                        seconds=seconds*10+unsigned(value[i]-'0');
                    }
                }
                retrySeen=true;
                retrySeconds=seconds;
            }
            if(equal(header+at,colon-at,"access-control-allow-origin")){
                publicRead=!originSeen && ((n==1 && value[0]=='*') || (expectedOrigin && equalBytes(value,n,expectedOrigin)));
                originSeen=true;
            }
            // The guest synthesizes response headers. Refuse embedding
            // when it would lose a framing or isolation requirement.
            if(equal(header+at,colon-at,"x-frame-options"))frameRestriction="X-Frame-Options";
            // Duplicate policies cannot grant permission. Opaque frames
            // cannot establish a same-site or same-origin exception.
            if(equal(header+at,colon-at,"cross-origin-resource-policy")){
                crossOriginResource=!corpSeen && n==12;
                for(unsigned i=0;crossOriginResource && i<n;++i)
                    if(value[i]!="cross-origin"[i])crossOriginResource=false;
                if(!crossOriginResource)frameRestriction="Resource policy";
                corpSeen=true;
            }
            if(equal(header+at,colon-at,"cross-origin-embedder-policy")){
                unsigned k=0;
                while(k<n && value[k]!=';')++k;
                // Reporting parameters never relax enforcement. This guest
                // uses require-corp even for credentialless child frames.
                requireCorp=equal(value,k,"require-corp")||equal(value,k,"credentialless");
                bool combined=false;
                for(unsigned i=k;i<n;++i)if(value[i]==',')combined=true;
                if(coepSeen || combined || (!requireCorp && !equal(value,k,"unsafe-none")))
                    frameRestriction="Embedder policy";
                coepSeen=true;
            }
            if(equal(header+at,colon-at,"content-security-policy")){
                policyOffset=first;
                policyLength=content_policy?0:n;
                content_policy=true;
            }
            if(equal(header+at,colon-at,"content-type")){
                unsigned k=0;while(k<n&&value[k]!=';'&&value[k]!=' '&&value[k]!='\t')++k;
                avType=equal(value,k,"video/mp4")?1:(equal(value,k,"audio/mp4")||equal(value,k,"audio/x-m4a"))?2:
                    equal(value,k,"audio/mpeg")?3:(equal(value,k,"audio/wav")||equal(value,k,"audio/x-wav")||equal(value,k,"audio/wave"))?4:0;
                media=media!=Missing?Other:equal(value,k,"text/html")?Html:equal(value,k,"text/plain")?Text:equal(value,k,"image/png")?Png:
                    equal(value,k,"image/jpeg")?Jpeg:equal(value,k,"image/webp")?WebP:equal(value,k,"image/svg+xml")?Svg:
                    (avType||equal(value,k,"application/octet-stream")||equal(value,k,"application/x-protobuf")||equal(value,k,"application/x-protobuffer"))?Binary:
                    equal(value,k,"application/json")?Json:equal(value,k,"text/css")?Css:(equal(value,k,"text/javascript")||equal(value,k,"application/javascript"))?Javascript:Other;
            }else if(equal(header+at,colon-at,"content-length")){
                if(known_length||!n)return fail("Invalid or repeated Content-Length");known_length=true;uint64_t size=0;
                for(unsigned i=0;i<n;++i){if(value[i]<'0'||value[i]>'9'||size>(DownloadLimit-(value[i]-'0'))/10)return fail("Invalid or excessive Content-Length");size=size*10+value[i]-'0';}
                content_length=size;
            }else if(equal(header+at,colon-at,"transfer-encoding")){
                if(transfer||!equal(value,n,"chunked")||header[7]!='1')return fail("Unsupported Transfer-Encoding");transfer=true;
            }else if(equal(header+at,colon-at,"content-encoding")){
                if(encoding)return fail("Duplicate Content-Encoding");
                gzip=allow_gzip&&equal(value,n,"gzip");
                if(!gzip&&!equal(value,n,"identity"))return fail("Unsupported Content-Encoding");
                encoding=true;
            }else if(equal(header+at,colon-at,"location")){
                if(located||!n||!copy(location,sizeof(location),value,n))return fail("Invalid redirect location");located=true;
            }
            at=end+2;
        }
        if(transfer&&known_length)return fail("Ambiguous HTTP body framing");
        if(validate&&!validate(header,header_used,status,transfer,known_length,content_length))
            return fail("HTTP response header mismatch");
        if(interim){
            status=headers=header_used=0;
            header[0]=0;
            return true;
        }
        redirect=status==301||status==302||status==303||status==307||status==308;
        if(redirect){if(!located)return fail("Redirect has no Location");state=Done;return true;}
        if(status!=200&&!(media==Html&&((allowRateLimitPage&&status==429)||(allowFrameError&&status==400))))
            return fail("Server returned an unsuccessful HTTP status");
        if(transfer)state=ChunkSize;else if(known_length){remaining=content_length;state=remaining?Fixed:Done;}else state=UntilClose;
        return true;
    }
    bool header_byte(char value){
        if(header_used+1>=sizeof(header))return fail("HTTP headers exceed 32 KiB");
        if(cr&&value!='\n')return fail("Invalid HTTP line ending");
        if(value=='\n'&&!cr)return fail("Invalid HTTP line ending");
        if((unsigned char)value<32&&value!='\t'&&value!='\r'&&value!='\n')return fail("Control byte in HTTP header");
        if((unsigned char)value==127)return fail("Control byte in HTTP header");
        cr=value=='\r';header[header_used++]=value;
        if(header_used>=4&&header[header_used-4]=='\r'&&header[header_used-3]=='\n'&&header[header_used-2]=='\r'&&value=='\n')return parse_headers();return true;
    }
    bool framing_byte(char value){
        if(state==ChunkEnd){if(!chunk_cr){if(value!='\r')return fail("Missing chunk terminator");chunk_cr=true;}
            else{if(value!='\n')return fail("Missing chunk terminator");chunk_cr=false;state=ChunkSize;}return true;}
        if(state==Trailers&&++trailer_bytes>8192)return fail("HTTP trailers exceed limit");
        if(cr){cr=false;if(value!='\n')return fail("Invalid chunk line ending");line[line_used]=0;
            if(state==ChunkSize){uint64_t size=0;unsigned digits=0;for(;digits<line_used&&hex(line[digits])>=0;++digits){unsigned d=(unsigned)hex(line[digits]);if(size>(DownloadLimit-d)/16)return fail("Chunk exceeds download limit");size=size*16+d;}
                if(!digits||(digits<line_used&&line[digits]!=';'))return fail("Invalid chunk size");
                if(size>DownloadLimit-received)return fail("Download exceeds 64 MiB");remaining=size;state=size?ChunkData:Trailers;
            }else if(!line_used)state=Done;
            else{unsigned colon=0;while(colon<line_used&&token(line[colon]))++colon;
                if(!colon||colon==line_used||line[colon]!=':'||equal(line,colon,"content-length")||equal(line,colon,"transfer-encoding")||equal(line,colon,"host"))return fail("Invalid HTTP trailer");}
            line_used=0;return true;
        }
        if(value=='\r'){cr=true;return true;}if(value=='\n'||((unsigned char)value<32&&value!='\t')||(unsigned char)value==127)return fail("Invalid byte in chunk framing");
        if(line_used+1>=sizeof(line))return fail("Chunk line exceeds limit");line[line_used++]=value;return true;
    }
    template<class Sink> bool feed(const unsigned char* input,size_t size,Sink sink){
        size_t at=0;
        while(at<size&&state!=Done&&state!=Failed){
            if(state==Headers){if(!header_byte((char)input[at++]))return false;continue;}
            if(state==ChunkSize||state==ChunkEnd||state==Trailers){if(!framing_byte((char)input[at++]))return false;continue;}
            size_t n=size-at;if(state!=UntilClose&&n>remaining)n=(size_t)remaining;
            if(n>DownloadLimit-received)return fail("Download exceeds 64 MiB");
            if(n&&!sink(input+at,n))return fail("Could not write download");received+=n;at+=n;
            if(state!=UntilClose){remaining-=n;if(!remaining)state=state==Fixed?Done:ChunkEnd;}
        }
        if(state==Failed)return false;
        if(at<size&&!redirect)return fail("Unexpected bytes after HTTP body");return true;
    }
    bool finish(bool authenticated_close){if(state==Done)return true;if(state==UntilClose&&authenticated_close){state=Done;return true;}return fail("Truncated HTTPS response");}
};
}
#endif
