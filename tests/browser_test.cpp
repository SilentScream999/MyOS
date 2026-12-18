#include <cassert>
#include <cstring>
#include <cstdio>
#include "user/browser/document.h"

static reader::Document page;
static reader::Layout layout;
int main(){
    native_https::Url base;
    assert(base.parse("https://host.test:4433/docs/sub/index?a=1"));
    char out[2049];
    auto check=[&](const char* ref,const char* expected){
        assert(native_https::resolve(base,ref,out));assert(!strcmp(out,expected));
    };
    check("../p?q=1#foo","https://host.test:4433/docs/p?q=1");
    check("?a=2","https://host.test:4433/docs/sub/index?a=2");
    check("/./index","https://host.test:4433/index");
    check("//new.test/","https://new.test/");
    check("../../../","https://host.test:4433/");
    const char* blocked[]={"javascript:alert(1)","http://other","//user@host","file:///etc","/%xx","//evil\\path"};
    for(const char* bad:blocked)
        assert(!native_https::resolve(base,bad,out));
    const char* types[]={"text/html; charset=UTF-8","TEXT/PLAIN","application/octet-stream",
                         "text/html\r\nContent-Type: text/plain","image/png"};
    using R=native_https::Response;
    R::Media expected[]={R::Html,R::Text,R::Other,R::Other,R::Png};
    for(int i=0;i<5;++i){
        R r;char msg[256];
        int n=snprintf(msg,sizeof(msg),"HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: 1\r\n\r\nz",types[i]);
        for(int j=0;j<n;++j)assert(r.feed((unsigned char*)msg+j,1,[](auto,size_t){return true;}));
        assert(r.media==expected[i]&&r.state==R::Done);
    }
    const char* encodings[]={"gzip","GZIP","deflate","gzip, br","gzip\r\nContent-Encoding: identity"};
    for(int i=0;i<5;++i){
        R r;r.allow_gzip=true;
        char msg[256];
        int n=snprintf(msg,sizeof(msg),"HTTP/1.1 200 OK\r\nContent-Encoding: %s\r\nContent-Length: 0\r\n\r\n",encodings[i]);
        bool ok=r.feed((unsigned char*)msg,n,[](auto,size_t){return true;});
        assert(ok==(i<2));
        if(ok)assert(r.gzip);
    }
    const char* html="<!DOCTYPE html><title>One &amp; two</title><script>leak()</script><style>leak</style>"
        "<h1>Reader</h1><p>Here is <a href='../hello?a=1&amp;b=2'>a link</a>!</p><img alt='cat'>";
    assert(page.load(html,strlen(html)));
    assert(!strcmp(page.title,"One & two")&&!strstr(page.body,"leak"));
    assert(strstr(page.body,"Here is a link!")&&strstr(page.body,"[cat]"));
    assert(!strcmp(page.links+1,"../hello?a=1&b=2"));
    auto advance=[](int size,char){return size/2;};
    layout.build(page,80,advance);
    bool found=false;
    for(unsigned i=0;i<layout.count;++i){
        auto f=layout.pieces[i];assert(f.x+f.width<=80&&f.start+f.count<=page.used);
        if(f.link){found=true;assert(layout.hit(f.x+1,f.y+1)==1);}
    }
    assert(found);
    int narrow=layout.height;layout.build(page,480,advance);assert(layout.height<narrow);
    assert(page.load("<a>plain</a>",12,true)&&!strcmp(page.body,"<a>plain</a>"));
    static char big[512*1024];memset(big,'x',sizeof(big));
    assert(page.load(big,sizeof(big))&&page.limited);
    layout.build(page,4,advance);assert(layout.limited);
    for(int n=1;n<400;++n){
        for(int j=0;j<n;++j)big[j]=(char)(j*n+17);
        page.load(big,n);layout.build(page,13,advance);
    }
    puts("PASS: HTML tokenizer, entities, hidden content, links, reflow, limits and HTTPS URL resolution");
}
