#include "user/browser/webcore/PassivePolicy.h"
#include "user/browser/Search.h"
#include <cassert>
#include <string>
#include <cstring>
#include <cstdio>
#include <initializer_list>

static void multiplePolicies(){
    using namespace native_https;
    const std::string field="Content-Security-Policy: ";
    const std::string one="script-src 'nonce-YWJj'";
    const std::string two="require-trusted-types-for 'script'";
    auto verify=[&](std::initializer_list<std::string> policies,bool valid){
        std::string wire="HTTP/1.1 103 Early Hints\r\nContent-Security-Policy: ignored\r\n\r\n"
                         "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 2\r\n";
        std::string joined;
        for(auto& part:policies){
            if(!joined.empty())joined+=',';
            joined+=part;
            wire+=field+part+"\r\n";
        }
        wire+="\r\nOK";
        Response r{};
        for(unsigned char c:wire)
            assert(r.feed(&c,1,[](const unsigned char*,size_t){return true;}));
        assert(r.finish(true));
        WebFrame::PassivePolicy policy{};
        policy.captureDocument(r);
        assert(policy.multiple==valid);
        assert(policy.text==(valid?joined:std::string()));
        Url target{};assert(target.parse("https://example.org/x"));
        assert(!policy.permits(true,true,target)&&!policy.permits(false,true,target,true));
        assert(!policy.permits(false,true,target,false,false,true));
        Url css{};
        assert(css.parse("https://example.org/assets/main.css"));
        const bool permitted=valid&&(joined==one+","+two||joined==two+","+one);
        assert(policy.listSheet(true,css)==permitted);
        assert(!policy.listSheet(false,css));
        for(auto value:{"https://example.org/file.js","https://example.org/a.css?x","https://example.org/a%2fb.css",
                        "https://example.org/../test.css","https://example.org:444/a.css","https://127.0.0.1/a.css"}){
            assert(css.parse(value));
            assert(!policy.listSheet(true,css));
        }
        policy.capture(r);
        assert(!policy.multiple && !policy.text[0]);
    };
    verify({one,two},true);verify({two,one},true);
    verify({one,"object-src 'none'; StYlE-SrC-eLeM 'self'"},true);
    verify({"DEFAULT-SRC 'none'",two},true);
    verify({one,"style-src *"},true);
    verify({"default-src *",two},true);
    verify({one,"script-src 'none'",two,"default-src *"},true);
    verify({one,two,one,two,one},false);
    verify({"",two},false);verify({one,""},false);
    verify({one,two+",script-src 'none'"},false);
    verify({one,std::string(8192,'a')},false);
    puts("PASS multiple CSP fields, 103 isolation, closed network policy and malformed list rejection");
}
int main(){
    multiplePolicies();
    constexpr char widget[]="<div class=\"g-recaptcha\">";
    constexpr char script[]="https://www.google.com/recaptcha/api.js";
    assert(BrowserSearch::verification("https://www.google.com/sorry/index",false,widget,sizeof(widget)-1));
    assert(BrowserSearch::verification("https://example.org/",true,script,sizeof(script)-1));
    assert(!BrowserSearch::verification("https://www.google.com/search?q=g-recaptcha",false,widget,sizeof(widget)-1));
    assert(!BrowserSearch::verification("https://www.google.com.invalid/sorry/",false,widget,sizeof(widget)-1));
    assert(!BrowserSearch::verification("https://example.org/",true,"g-recaptch",10));
    assert(!BrowserSearch::verification("https://example.org/",true,"Try later",9));
    const char* search="https://www.google.com/search?q=one%20two";
    assert(BrowserSearch::sameQuery(search,"https://www.google.com/search?hl=en&q=one+two"));
    assert(BrowserSearch::sameQuery(search,"https://www.google.com/search?q=one+two&sg_ss=E%3Atest"));
    for(auto other:{"https://www.google.com/search?q=one+two&q=three",
                    "https://www.google.com/search?q=one+two&%71=three",
                    "https://www.google.com/search?q=one+two%00other",
                    "https://www.google.com/search?q=other",
                    "https://www.google.com/search?q=",
                    "https://www.google.com/search?x=one+two",
                    "https://www.google.com/url?q=one+two",
                    "https://www.google.com:444/search?q=one+two",
                    "https://www.google.com.invalid/search?q=one+two",
                    "http://www.google.com/search?q=one+two"})
        assert(!BrowserSearch::sameQuery(search,other));
    native_https::Url target;
    assert(target.parse("https://images.test/thumb.jpg"));
    WebFrame::PassivePolicy policy{};
    auto capture=[&](const char* text){
        native_https::Response response{};
        response.content_policy=true;
        response.policyLength=strlen(text);
        memcpy(response.header,text,response.policyLength);
        policy.capture(response);
    };
    native_https::Response document{};
    document.status=200;
    document.media=native_https::Response::Html;
    policy.capture(document);
    policy.recover(document,false);
    assert(!policy.recoveredImage(target));
    policy.recover(document,true);
    assert(policy.recoveredImage(target)&&policy.blockScripts);
    assert(!policy.permits(false,false,target,true)&&!policy.permits(true,false,target));
    assert(target.parse("https://10.0.2.2/p.png")&&!policy.recoveredImage(target));
    assert(target.parse("https://images.test:8443/p.png")&&!policy.recoveredImage(target));
    assert(target.parse("https://images.test/thumb.jpg"));
    policy.capture(document);
    assert(!policy.recoveredImage(target));
    document.content_policy=true;
    for(auto header:{"","img-src 'none'","img-src *, img-src 'none'"}){
        capture(header);
        policy.recover(document,true);
        assert(!policy.recoveredImage(target)&&!policy.permits(false,false,target));
    }
    auto frame=[&]{return policy.permits(false,false,target,false,true);};
    capture("frame-src https://images.test/widget/; script-src https://images.test/widget/start.js");
    assert(target.parse("https://images.test/widget/start.js?v=1") && frame() && policy.permits(false,false,target,true));
    for(auto path:{"https://images.test/Widget/start.js","https://images.test/widget2/start.js",
                   "https://other.test/widget/start.js","https://images.test/widget/../start.js",
                   "https://images.test/widget/%2e%2e/start.js","https://images.test:444/widget/start.js"}){
        assert(target.parse(path) && !frame() && !policy.permits(false,false,target,true));
    }
    assert(target.parse("https://images.test/widget/start.js.extra") && frame() && !policy.permits(false,false,target,true));
    assert(target.parse("https://images.test/thumb.jpg"));
    capture("default-src images.test");
    assert(frame());
    capture("default-src images.test; child-src 'none'");
    assert(!frame());
    capture("child-src 'none'; frame-src https://images.test");
    assert(frame());
    capture("frame-src 'none'; child-src images.test; default-src images.test");
    assert(!frame());
    capture("script-src 'none'; default-src images.test; style-src 'self'");
    assert(policy.permits(false,false,target));
    assert(!policy.permits(true,false,target));
    assert(policy.permits(true,true,target));
    capture("default-src 'self'; style-src-elem 'none'; img-src https://images.test");
    assert(!policy.permits(true,true,target));
    assert(policy.permits(false,false,target));
    assert(!policy.permits(false,true,target,true));
    capture("script-src images.test; script-src-elem 'none'");
    assert(!policy.permits(false,false,target,true));
    capture("script-src 'none'; script-src-elem https://images.test");
    assert(policy.permits(false,false,target,true));
    policy.blockScripts=true;
    assert(!policy.permits(false,false,target,true));
    capture("script-src 'self'");
    assert(policy.permits(false,true,target,true));
    assert(!policy.permits(false,false,target,true));
    capture("script-src images.test, script-src 'none'");
    assert(!policy.permits(false,false,target,true));
    capture("img-src https://images.test; script-src images.test");
    target.port=444;
    assert(!policy.permits(false,false,target,true));
    assert(!policy.permits(false,false,target));
    target.port=443;
    for(auto text:{"", "img-src badimages.test", "img-src images.test.bad", "img-src 'none'; img-src images.test",
                   "img-src images.test, img-src 'none'", "script-src 'none'"}){
        capture(text);
        assert(!policy.permits(false,false,target));
    }
    for(auto text:{"img-src *.images.test","img-src https://*.images.test","img-src https:","img-src *"}){
        capture(text);
        assert(target.parse("https://cdn.images.test/thumb.jpg")&&policy.permits(false,false,target));
    }
    capture("img-src https://*.images.test/assets/");
    assert(target.parse("https://cdn.images.test/assets/a.jpg")&&policy.permits(false,false,target));
    for(auto url:{"https://images.test/assets/a.jpg","https://badimages.test/assets/a.jpg",
                  "https://cdn.images.test.attacker.test/assets/a.jpg","https://cdn.images.test/other/a.jpg"}){
        assert(target.parse(url)&&!policy.permits(false,false,target));
    }
    capture("default-src 'none'; media-src https://images.test");
    assert(target.parse("https://images.test/clip.mp4")&&policy.permits(false,false,target,false,false,true));
    assert(!policy.permits(false,false,target));
    assert(target.parse("https://badimages.test/clip.mp4")&&!policy.permits(false,false,target,false,false,true));
    capture("media-src 'none'; default-src *");
    assert(!policy.permits(false,false,target,false,false,true));
    capture("default-src 'none'");
    assert(!policy.permits(false,false,target,false,false,true));
    capture("script-src 'none'");
    assert(policy.permits(false,false,target,false,false,true));
    puts("PASS: resource and media CSP fallback, scope, wildcard host boundaries and rejection");
}
