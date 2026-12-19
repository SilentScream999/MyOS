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
    bool permits(bool style,bool same,const native_https::Url& target,bool script=false) const {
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
            int rank=script ? (named("script-src-elem")?3:named("script-src")?2:0)
                : style&&named("style-src-elem")?3:named(style?"style-src":"img-src")?2:named("default-src")?1:0;
            bool matches=false;
            while(text[i]&&text[i]!=';'){
                while(space())++i;
                unsigned token=i;
                while(text[i]&&text[i]!=';'&&!space())++i;
                if(same&&equal(text+token,i-token,"'self'"))matches=true;
                if(i-token>=8&&equal(text+token,8,"https://"))token+=8;
                if(target.port==443 && equal(text+token,i-token,target.host))matches=true;
            }
            if(rank>priority){priority=rank;allowed=matches;}
            if(text[i])++i;
        }
        return allowed;
    }
};
}
