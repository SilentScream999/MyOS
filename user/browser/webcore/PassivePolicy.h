#pragma once
#include "user/tls/http.h"

namespace WebFrame {
// A conservative subset for script-disabled pages. Keep this decision
// in the parent even if a compromised renderer requests a different URL.
struct PassivePolicy {
    char text[8192];
    void capture(const native_https::Response& response){
        text[0]=0;
        if(response.content_policy && response.policyLength)
            native_https::copy(text,sizeof(text),response.header+response.policyOffset,response.policyLength);
    }
    bool permits(bool style,bool same,const native_https::Url& target) const {
        using native_https::equal;
        if(!text[0])return false;
        int priority=0;
        bool allowed=false;
        for(unsigned i=0;text[i];){
            auto space=[&]{return text[i]==' '||text[i]=='\t';};
            while(space())++i;
            unsigned start=i;
            while(text[i]&&text[i]!=';'&&!space())++i;
            auto named=[&](const char* name){return equal(text+start,i-start,name);};
            int rank=style&&named("style-src-elem")?3:named(style?"style-src":"img-src")?2:named("default-src")?1:0;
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
        // Multiple policies must all pass. Decline combined lists.
        for(char c:text){if(!c)break;if(c==',')return false;}
        return allowed;
    }
};
}
