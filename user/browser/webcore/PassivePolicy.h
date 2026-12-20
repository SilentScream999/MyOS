#pragma once
#include "user/tls/http.h"

namespace WebFrame {
// A conservative network allowlist in addition to WebKit CSP enforcement. Keep this decision
// in the parent even if a compromised renderer requests a different URL.
struct PassivePolicy {
    char text[8192];
    bool blockScripts=false;
    void capture(const native_https::Response& response){
        blockScripts=false;
        text[0]=0;
        if(!response.content_policy || !response.policyLength || response.policyLength>=sizeof(text))return;
        const char* input=response.header+response.policyOffset;
        for(unsigned i=0;i<response.policyLength;++i){
            auto c=static_cast<unsigned char>(input[i]);
            if(c==',' || (c<32 && c!='\t') || c>126)return;
        }
        native_https::copy(text,sizeof(text),input,response.policyLength);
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
        if(!text[0] || (script && blockScripts))return false;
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
