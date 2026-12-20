#pragma once
#include "user/tls/http.h"

namespace BrowserSearch {
// Only inspect rate-limit HTML and Google's verification route. A normal
// results page may mention reCAPTCHA in the search text or a result.
inline bool verification(const char* address,bool limited,const char* html,unsigned size){
    if(!limited){
        native_https::Url url;
        if(!url.parse(address)||url.port!=443)return false;
        constexpr char host[]="www.google.com";
        for(unsigned i=0;i<sizeof(host);++i)if(url.host[i]!=host[i])return false;
        if(!native_https::equal(url.target,6,"/sorry")||
           (url.target[6]&&url.target[6]!='/'&&url.target[6]!='?'))return false;
    }
    for(unsigned i=0;i<size;++i){
        if(html[i]=='/'&&size-i>=11&&native_https::equal(html+i,11,"/recaptcha/"))return true;
        if((html[i]=='g'||html[i]=='G')&&size-i>=11&&native_https::equal(html+i,11,"g-recaptcha"))return true;
    }
    return false;
}

// Restrict automatic navigation to the same query on the provider's
// HTTPS results page. Reject ambiguous duplicate or escaped parameter names.
inline bool query(const char* address,char (&out)[2049]){
    native_https::Url url;
    if(!url.parse(address)||url.port!=443)return false;
    constexpr char host[]="www.google.com";
    for(unsigned i=0;i<sizeof(host);++i)if(url.host[i]!=host[i])return false;
    constexpr char path[]="/search?";
    for(unsigned i=0;i<sizeof(path)-1;++i)if(url.target[i]!=path[i])return false;
    const char* p=url.target+sizeof(path)-1;
    bool found=false;
    while(*p){
        const char* name=p;
        while(*p&&*p!='='&&*p!='&'){
            if(*p=='%'||*p==';')return false;
            ++p;
        }
        bool search=p==name+1&&*name=='q';
        if(*p=='=')++p;
        unsigned n=0;
        while(*p&&*p!='&'){
            char c=*p++;
            if(c==';')return false;
            if(!search)continue;
            if(c=='+')c=' ';
            else if(c=='%'){
                c=char(native_https::hex(p[0])*16+native_https::hex(p[1]));
                p+=2;
            }
            if(!c)return false;
            out[n++]=c;
        }
        if(search){
            if(found||!n)return false;
            found=true;out[n]=0;
        }
        if(*p)++p;
    }
    return found;
}
inline bool sameQuery(const char* from,const char* to){
    char a[2049],b[2049];
    if(!query(from,a)||!query(to,b))return false;
    for(unsigned i=0;;++i){
        if(a[i]!=b[i])return false;
        if(!a[i])return true;
    }
}
}
