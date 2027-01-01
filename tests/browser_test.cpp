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
                         "text/html\r\nContent-Type: text/plain","image/png","image/jpeg; x=1","IMAGE/WEBP","image/jpg",
                         "text/css; charset=utf-8","application/javascript","text/javascript","text/javascriptx",
                         "application/json; charset=UTF-8","image/svg+xml","application/jsonx"};
    using R=native_https::Response;
    R::Media expected[]={R::Html,R::Text,R::Binary,R::Other,R::Png,R::Jpeg,R::WebP,R::Other,
                         R::Css,R::Javascript,R::Javascript,R::Other,R::Json,R::Svg,R::Other};
    static_assert(sizeof(types)/sizeof(*types)==sizeof(expected)/sizeof(*expected));
    for(unsigned i=0;i<sizeof(types)/sizeof(*types);++i){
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
    const char* unicode="<a href='/'>Cafe\xcc\x81 &amp; \xc3\xa9</a>";
    assert(page.load(unicode,strlen(unicode))&&!strcmp(page.body,"Cafe\xcc\x81 & \xc3\xa9"));
    auto measure=[](int,const char* s,unsigned n,int* widths){
        int w=0;
        for(unsigned i=0;i<n;++i){
            // Simulate a combining mark clustered with the previous e.
            bool continuation=(s[i]&192)==128||(unsigned char)s[i]==0xcc;
            if(widths)widths[i]=continuation?-1:6;
            if(!continuation)w+=6;
        }
        return w;
    };
    layout.build(page,6,advance,measure);
    assert(layout.pieces[3].start==3&&layout.pieces[3].count==3);
    assert(layout.pieces[3].width==6&&layout.hit(5,layout.pieces[3].y)==1);
    assert(page.load("\xc0\x80\xed\xa0\x80\xf4\x90\x80\x80",9,true));
    assert(!strcmp(page.body,"?????????"));
    char boundary[258];memset(boundary,'z',254);
    memcpy(boundary+254,"\xf0\x9f\x8c\x90",4);
    assert(page.load(boundary,sizeof(boundary),true));
    layout.build(page,3000,advance,measure);
    assert(layout.count==2&&layout.pieces[0].count==254&&layout.pieces[1].count==4);
#ifdef TEST_WEBCORE
    const char* fragment="<title>A &amp; B</title><script>let link='<a href=bad>bad</a>';</script>"
                         "<a href='../doc?x&amp;y' href='bad'>&NotEqualTilde;!</a>";
    assert(page.load(fragment,strlen(fragment)) && !strcmp(page.title,"A & B"));
    assert(!strcmp(page.body,"\xe2\x89\x82\xcc\xb8!") && !strcmp(page.links+1,"../doc?x&y"));
    const char* mixed="x\0y\r\n\xff\xf0\x9f\x8c\x90";
    assert(page.load(mixed,10) && strstr(page.body,"y") && strstr(page.body,"\xf0\x9f\x8c\x90"));
    char many[2048]="<p";
    for(int i=0;i<256;++i)strcat(many," a");
    strcat(many,">x");
    assert(page.load(many,strlen(many)));
    strcpy(many+strlen(many)-2," a>x");
    assert(!page.load(many,strlen(many)));
    assert(reader_resolve("https://example.org/a/b", "%2e%2E/c#fragment",out));
    assert(!strcmp(out,"https://example.org/c"));
    for(auto ref:blocked)assert(!reader_resolve("https://example.org/",ref,out));
    assert(!reader_resolve("https://example.org/", "//0x7f000001/",out));
    puts("PASS: WebCore entities, raw text, attribute limits and WebKit URL checks");
#endif
    static char big[512*1024];memset(big,'x',sizeof(big));
    assert(page.load(big,sizeof(big))&&page.limited);
    layout.build(page,4,advance);assert(layout.limited);
    for(int n=1;n<400;++n){
        for(int j=0;j<n;++j)big[j]=(char)(j*n+17);
        page.load(big,n);layout.build(page,13,advance);
    }
    puts("PASS: HTML tokenizer, entities, hidden content, links, reflow, limits and HTTPS URL resolution");
}
