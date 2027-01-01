#pragma once
#include "ScriptGrants.h"
#include "user/tls/http.h"

namespace WebFrame {
// A conservative network allowlist in addition to WebKit CSP enforcement. Keep this decision
// in the parent even if a compromised renderer requests a different URL.
struct PassivePolicy {
    ScriptGrants grants;
    char text[8192];
    bool blockScripts=false;
    // Only the broker may carry over the image permission of an active
    // document on automatic recovery. A missing parsed policy string
    // alone is insufficient: multiple or malformed headers also clear it.
    bool recoveredImages=false;
    void recover(const native_https::Response& response,bool wasActive){
        blockScripts=true;
        recoveredImages=wasActive && !response.content_policy && !text[0] &&
            response.status==200 && response.media==native_https::Response::Html;
    }
    bool recoveredImage(const native_https::Url& target) const {
        return recoveredImages && blockScripts && target.port==443 &&
            (!target.literal || native_https::publicAssetAddress(target.address));
    }
    void capture(const native_https::Response& response){
        grants={};
        multiple=blockScripts=recoveredImages=false;
        text[0]=0;
        if(!response.content_policy || !response.policyLength || response.policyLength>=sizeof(text))return;
        const char* input=response.header+response.policyOffset;
        for(unsigned i=0;i<response.policyLength;++i){
            auto c=static_cast<unsigned char>(input[i]);
            if(c==',' || (c<32 && c!='\t') || c>126)return;
        }
        native_https::copy(text,sizeof(text),input,response.policyLength);
    }
    // A list of policies is an intersection, not a single directive list.
    // Only the top-level document can use this path. Pass each intact field
    // to WebCore. Only the closed stylesheet and script paths can grant network access.
    bool multiple=false;
    void captureDocument(const native_https::Response& response){
        capture(response);
        if(!response.content_policy || response.policyLength || response.status!=200 ||
            response.media!=native_https::Response::Html || response.header_used>sizeof(response.header))return;
        const char* h=response.header;
        unsigned used=0,count=0;
        for(unsigned at=0;at+1<response.header_used;){
            unsigned end=at;
            while(end+1<response.header_used && !(h[end]=='\r'&&h[end+1]=='\n'))++end;
            if(end+1>=response.header_used)break;
            if(end==at){
                if(count>=2 && end+2==response.header_used){
                    text[used]=0;
                    multiple=true;
                    return;
                }
                break;
            }
            unsigned colon=at;
            while(colon<end&&h[colon]!=':')++colon;
            if(colon<end && native_https::equal(h+at,colon-at,"content-security-policy")){
                unsigned first=colon+1,last=end;
                while(first<last && (h[first]==' '||h[first]=='\t'))++first;
                while(first<last && (h[last-1]==' '||h[last-1]=='\t'))--last;
                if(++count>4 || first==last || used+(count>1)+last-first>=sizeof(text))break;
                if(count>1)text[used++]=',';
                for(unsigned i=first;i<last;++i){
                    unsigned char c=h[i];
                    if(c==',' || (c<32&&c!='\t') || c>126){text[0]=0;return;}
                    text[used++]=c;
                }
            }
            at=end+2;
        }
        text[0]=0;
    }
    // Only accept anonymous local stylesheets when no field governs CSS.
    // A conservative substring test also rejects unknown syntax containing
    // a style/default source directive. WebCore checks the complete list.
    bool listSheet(bool same,const native_https::Url& target) const {
        if(!multiple||!same||blockScripts||!text[0])return false;
#ifdef WYZAR_ASSET_TEST_PORT
        if(!(target.literal&&target.address==0x0a000202&&target.port==WYZAR_ASSET_TEST_PORT))
#endif
        if(target.literal||target.port!=443)return false;
        unsigned n=0;
        for(;target.target[n];++n){
            char c=target.target[n];
            if(c=='?'||c=='%'||(c=='.'&&target.target[n+1]=='.'))return false;
        }
        if(n<5||!native_https::equal(target.target+n-4,4,".css"))return false;
        for(unsigned i=0;text[i];++i){
            if(text[i]=='d'||text[i]=='D'||text[i]=='s'||text[i]=='S'){
                unsigned left=0;
                while(left<11&&text[i+left])++left;
                if((left>=9&&native_https::equal(text+i,9,"style-src"))||
                    (left==11&&native_https::equal(text+i,11,"default-src")))return false;
            }
        }
        return true;
    }
    // Match literal paths only. Leave escapes and ambiguous paths blocked
    // rather than normalizing them differently from WebCore or the server.
    static bool pathSource(const char* source,unsigned n,const native_https::Url& url){
        unsigned slash=0;
        while(slash<n && source[slash]!='/')++slash;
        if(slash==n || !native_https::equal(source,slash,url.host))return false;
        const char* path=url.target;
        unsigned length=0;
        while(path[length] && path[length]!='?'){
            char c=path[length];
            if(c=='%' || c=='\\' || (c=='/' && (path[length+1]=='.'||path[length+1]=='/')))return false;
            ++length;
        }
        if(length<n-slash || (source[n-1]!='/' && length!=n-slash))return false;
        for(unsigned i=slash;i<n;++i)if(source[i]!=path[i-slash])return false;
        return true;
    }
    static bool hostSource(const char* source,unsigned n,const native_https::Url& url){
        if(url.port!=443)return false;
        unsigned hostLength=0;
        while(hostLength<n&&source[hostLength]!='/')++hostLength;
        bool wildcard=hostLength>2&&source[0]=='*'&&source[1]=='.';
        unsigned hostSize=0;while(url.host[hostSize])++hostSize;
        if(wildcard){
            unsigned suffix=hostLength-1; // includes the leading dot
            if(hostSize<=suffix)return false;
            for(unsigned i=0;i<suffix;++i)
                if(native_https::lower(url.host[hostSize-suffix+i])!=native_https::lower(source[1+i]))return false;
        }else if(!native_https::equal(source,hostLength,url.host))return false;
        if(hostLength==n)return true;
        if(!wildcard)return pathSource(source,n,url);
        char expanded[2049];
        unsigned tail=n-hostLength;
        if(hostSize+tail>=sizeof(expanded))return false;
        for(unsigned i=0;i<hostSize;++i)expanded[i]=url.host[i];
        for(unsigned i=0;i<tail;++i)expanded[hostSize+i]=source[hostLength+i];
        expanded[hostSize+tail]=0;
        return pathSource(expanded,hostSize+tail,url);
    }
    bool permits(bool style,bool same,const native_https::Url& target,bool script=false,bool frame=false,bool media=false) const {
        using native_https::equal;
        if(multiple || !text[0] || (script && blockScripts))return false;
        int priority=0;
        bool allowed=false;
        for(unsigned i=0;text[i];){
            auto space=[&]{return text[i]==' '||text[i]=='\t';};
            while(space())++i;
            unsigned start=i;
            while(text[i]&&text[i]!=';'&&!space())++i;
            auto named=[&](const char* name){return equal(text+start,i-start,name);};
            int rank=frame ? (named("frame-src")?3:named("child-src")?2:named("default-src")?1:0)
                : media ? (named("media-src")?2:named("default-src")?1:0)
                : script ? (named("script-src-elem")?3:named("script-src")?2:0)
                : style&&named("style-src-elem")?3:named(style?"style-src":"img-src")?2:named("default-src")?1:0;
            bool matches=false;
            while(text[i]&&text[i]!=';'){
                while(space())++i;
                unsigned token=i;
                while(text[i]&&text[i]!=';'&&!space())++i;
                if(same&&equal(text+token,i-token,"'self'"))matches=true;
                if(equal(text+token,i-token,"*")||equal(text+token,i-token,"https:"))matches=true;
                if(i-token>=8&&equal(text+token,8,"https://"))token+=8;
                if(hostSource(text+token,i-token,target))matches=true;
            }
            if(rank>priority){priority=rank;allowed=matches;}
            if(text[i])++i;
        }
        return allowed || (media&&!priority);
    }
};
}
