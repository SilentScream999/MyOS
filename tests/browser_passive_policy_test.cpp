#include "user/browser/webcore/PassivePolicy.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <initializer_list>

int main(){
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
    puts("PASS: resource CSP fallback, scope and rejection");
}
