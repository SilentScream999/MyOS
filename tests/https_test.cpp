#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "user/tls/http.h"
extern "C" int wyzar_tls_snprintf(char*,size_t,const char*,...);
using namespace native_https;
static bool decode(const std::string& wire,std::string& output,size_t step,bool notify=true){
    Response response;for(size_t at=0;at<wire.size();at+=step){size_t n=wire.size()-at;if(n>step)n=step;
        if(!response.feed((const unsigned char*)wire.data()+at,n,[&](const unsigned char* bytes,size_t count){output.append((const char*)bytes,count);return true;}))return false;}
    return response.finish(notify);
}
int main(){
    static_assert(publicAssetAddress(0x08080808) && publicAssetAddress(0xac200001));
    for(uint32_t ip:{0u,0x0a000202u,0x7f000001u,0xa9fea9feu,0xac100000u,0xac1fffffu,
                     0xc0a80001u,0x64400001u,0x647fffffu,0xc0000201u,0xc6120001u,
                     0xc6336401u,0xcb007101u,0xe0000001u,0xffffffffu})
        assert(!publicAssetAddress(ip));
    for(const char* fields:{"", "Access-Control-Allow-Origin: null\r\n",
            "Access-Control-Allow-Origin: *\r\n", "Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Origin: *\r\n"}){
        std::string wire=std::string("HTTP/1.1 200 OK\r\nContent-Type: application/json; charset=utf-8\r\n")+fields+"Content-Length: 2\r\n\r\n{}";
        Response r;
        assert(r.feed(reinterpret_cast<const unsigned char*>(wire.data()),wire.size(),
            [](const unsigned char*,size_t){return true;}));
        assert(r.media==Response::Json);
        assert(r.publicRead==(!strcmp(fields,"Access-Control-Allow-Origin: *\r\n")));
    }
    Url url;assert(url.parse("https://Example.org:8443/path?q=1#fragment")&&!strcmp(url.host,"example.org")&&!strcmp(url.target,"/path?q=1")&&url.port==8443);
    assert(url.parse("https://example.org?key=1")&&!strcmp(url.target,"/?key=1"));
    assert(url.parse("https://192.0.2.1/")&&url.literal&&url.address==0xc0000201);
    const char* invalid[]={"","http://example.org/","https://user@example.org/","https://[::1]/","https://host:0/","https://host:65536/",
        "https://host:-1/","https://host:/","https://-host/","https://host-/","https://host../","https://host./","https://256.0.0.1/",
        "https://01.0.0.1/","https://host/line\r\nInjected:yes","https://host/%","https://host/%0","https://host/%xy","https://host\\path/"};
    for(auto input:invalid)assert(!url.parse(input));
    assert(!url.parse((std::string("https://")+std::string(254,'a')+"/").c_str()));
    assert(!url.parse((std::string("https://host/")+std::string(2048,'a')).c_str()));
    std::string body;for(unsigned i=0;i<150000;++i)body+=(char)(i*13);
    for(size_t step:{1,7,4096,200000}){
        std::string output;assert(decode("HTTP/1.1 200 OK\r\nContent-Length: 150000\r\n\r\n"+body,output,step)&&output==body);
        output.clear();assert(decode("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4;foo=bar\r\nWYZ!\r\n3\r\nabc\r\n0\r\nX-Result: yes\r\n\r\n",output,step)&&output=="WYZ!abc");
    }
    const char* bad[]={"HTTP/1.1 200 OK\n\n","HTTP/1.1 200 OK\rX","HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nabc",
        "HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nabcd","HTTP/1.1 200 OK\r\nContent-Length: +3\r\n\r\nabc",
        "HTTP/1.1 200 OK\r\nContent-Length: 3\r\nContent-Length: 3\r\n\r\nabc",
        "HTTP/1.1 200 OK\r\nContent-Length: 67108865\r\n\r\n","HTTP/1.1 200 OK\r\nContent-Length: 999999999999999999999\r\n\r\n",
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Length: 0\r\n\r\n0\r\n\r\n",
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip, chunked\r\n\r\n","HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\n\r\n",
        "HTTP/1.1 200 OK\r\n Header: folded\r\n\r\n","HTTP/1.1 404 Nope\r\nContent-Length: 0\r\n\r\n",
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n1\r\naX\n0\r\n\r\n",
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n1\r\na\r\n",
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4000001\r\n",
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nContent-Length: 0\r\n\r\n"};
    for(auto wire:bad)for(size_t step:{1,4096}){std::string output;assert(!decode(wire,output,step));}
    std::string output;assert(!decode("HTTP/1.1 200 OK\r\n\r\nbody",output,2,false));output.clear();assert(decode("HTTP/1.1 200 OK\r\n\r\nbody",output,2,true)&&output=="body");
    output.clear();assert(!decode("HTTP/1.1 200 OK\r\nX-Fill: "+std::string(33000,'a')+"\r\n\r\n",output,17));
    Response response;std::string redirect="HTTP/1.1 302 Found\r\nLocation: https://example.org/new\r\nContent-Length: 0\r\n\r\n";
    assert(response.feed((const unsigned char*)redirect.data(),redirect.size(),[](const unsigned char*,size_t){return false;})&&response.redirect&&!strcmp(response.location,"https://example.org/new"));
    uint32_t seed=1;for(unsigned test=0;test<5000;++test){std::string bytes;for(unsigned i=0;i<(test%256);++i){seed=seed*1664525+1013904223;bytes+=(char)(seed>>24);}std::string result;decode(bytes,result,7);url.parse(bytes.c_str());}
    char ours[96],host[96];assert(wyzar_tls_snprintf(ours,sizeof(ours),"%s %02x %08u %ld %.*s","test",15,27,-9223372036854775807l,3,"abcdef")==snprintf(host,sizeof(host),"%s %02x %08u %ld %.*s","test",15,27,-9223372036854775807l,3,"abcdef")&&!strcmp(ours,host));
    char nonterminated[3]={'a','b','c'};assert(wyzar_tls_snprintf(ours,sizeof(ours),"%.*s",3,nonterminated)==3&&!strcmp(ours,"abc"));
    assert(wyzar_tls_snprintf(ours,4,"abcdef")==6&&!strcmp(ours,"abc"));assert(wyzar_tls_snprintf(nullptr,0,"%u",123)==3);
    puts("PASS: HTTPS URL bounds/injection rejection, fragmented fixed/chunked bodies, ambiguous/oversized/truncated response rejection, authenticated-close framing, redirects, parser mutation checks and bounded TLS formatting");
}
