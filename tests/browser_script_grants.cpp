#include "user/browser/webcore/ScriptGrants.h"
#include "user/browser/webcore/PageWire.h"
#include <cassert>
#include <iostream>
#include <string>
int main(){
    WebFrame::ScriptGrants g;
    static_assert(sizeof(g.thumbOffset)+sizeof(g.thumbs)==8192);
    static_assert(WebFrame::iconStarts*WebFrame::iconBytes<=640*1024);
    {
        const char* portrait="https://i.ytimg.com/vi/0ABCdef_h-9/oar2.jpg?sqp=t&rs=x";
        assert(g.stillLimit(portrait)==g.portraitBytes);
        assert(g.stillLimit("https://i.ytimg.com/vi/0ABCdef_h-9/oar2.jpg")==g.stillBytes);
        assert(g.stillLimit("https://i.ytimg.com/vi/0ABCdef_h-9/hq720.jpg?sqp=t&rs=x")==g.stillBytes);
        native_https::Response r;
        r.status=200;r.media=r.Jpeg;r.known_length=true;r.content_length=139638;
        assert(!g.stillResponse(r,g.stillBytes,139638));
        assert(g.stillResponse(r,g.portraitBytes,139638));
        r.content_length=g.portraitBytes;
        assert(g.stillResponse(r,g.portraitBytes,g.portraitBytes));
        ++r.content_length;
        assert(!g.stillResponse(r,g.portraitBytes,g.portraitBytes+1));
        assert(!g.stillResponse(r,g.portraitBytes,139638));
        r.content_length=139638;r.gzip=true;
        assert(!g.stillResponse(r,g.portraitBytes,139638));
        r.gzip=false;r.known_length=false;
        assert(!g.stillResponse(r,g.portraitBytes,139638));
        r.known_length=true;r.media=r.Png;
        assert(!g.stillResponse(r,g.portraitBytes,139638));
        unsigned held=g.portraitBytes;
        assert(g.startStill(portrait)&&g.finishStill(held,139638,139638)&&g.stillReserved==139638);
        g={};
    }
    std::cout<<"PASS fixed-length portrait JPEG, exact fit, unsupported format, compressed and over-limit denial"<<std::endl;
    const auto* photo="https://i.ytimg.com/vi/00000000000/hq720.jpg";
    const auto* face="https://yt3.ggpht.com/anything";
    for(unsigned i=0;i<24;++i)assert(g.startStill(photo));
    assert(g.stillReserved==g.stillTotal&&!g.startStill(face)&&!g.startStill(photo));
    g={};
    for(unsigned i=0;i<20;++i)assert(g.startStill(photo));
    for(unsigned i=0;i<16;++i)assert(g.startStill(face));
    assert(g.stillReserved==g.stillTotal&&!g.startStill(face)&&!g.startStill(photo));
    g={};
    for(unsigned i=0;i<g.stillStarts;++i)assert(g.startStill(face));
    assert(g.starts==g.stillStarts&&!g.startStill(face)&&!g.startStill(photo));
    g={};
    assert(g.startStill(photo)&&g.startStill(face));
    unsigned a=g.stillBytes,b=g.avatarBytes;
    assert(g.finishStill(b,1572,1200)&&!b && g.stillReserved==a+1572);
    assert(!g.finishStill(b,1,1)&&g.stillReserved==a+1572);
    assert(g.finishStill(a,16000,64000)&&!a && g.stillReserved==65572);
    for(unsigned i=0;i<4;++i){
        assert(g.startStill(photo));
        unsigned held=g.stillBytes,before=g.stillReserved;
        unsigned size=i<2?0:g.stillBytes+1;
        assert(!g.finishStill(held,i%2?1:size,i%2?size:1));
        assert(!held&&g.stillReserved==before);
    }
    g={};
    for(unsigned i=0;i<g.stillStarts;++i){
        unsigned held=g.stillBytes;
        assert(g.startStill(photo)&&g.finishStill(held,71000,71000));
        assert(g.stillReserved==71000*(i+1)&&g.stillReserved<=g.stillTotal);
    }
    assert(!g.startStill(face)&&!g.startStill(photo));
    std::cout<<"PASS two reservations, wire and decoded limits, failed transfers, single settlement, hard start count"<<std::endl;
    std::cout<<"PASS fixed URL storage, anonymous stills 3 MiB, icon budget 640 KiB"<<std::endl;
    for(unsigned i=0;i<96;++i)assert(g.scheduleSoon());
    for(unsigned i=0;i<512;++i)assert(!g.scheduleSoon());
    assert(g.scheduledPolls==96);
    std::string policy;
    std::getline(std::cin,policy);
    std::string doc((std::istreambuf_iterator<char>(std::cin)),{});
    const char *url="https://www.youtube.com/";
    auto test=[&](std::string html,std::string csp){
        g.capture(html.data(),html.size(),url,csp.c_str());
        return g.count;
    };
    std::cout<<"approved declarations "<<test(doc,policy)<<std::endl;
    std::cout<<"style "<<bool(g.style[0])<<" thumbnails "<<g.thumbCount<<std::endl;
    std::string nonce="abcDEF1234567890123456";
    std::string base="base-uri 'self';object-src 'none';script-src 'report-sample' 'nonce-"+nonce+"' 'unsafe-inline' 'strict-dynamic' https: http: 'unsafe-eval'";
    std::string types="require-trusted-types-for 'script'";
    std::string src="https://www.youtube.com/test.js";
    std::string tag="<script src=\""+src+"\" nonce=\""+nonce+"\"></script>";
    auto p=base+","+types;
    assert(test(tag,p)==1&&g.take(src.c_str())&&!g.take(src.c_str()));
    assert(test(tag,types+","+base)==1);
    assert(!test(tag,p+",script-src 'none'"));
    assert(!test(tag,p+";default-src 'none'"));
    assert(!test(tag,p+";script-src-elem 'none'"));
    assert(!test(tag,"script-src *,"+types));
    assert(!test(tag,p.substr(1)));
    auto bad=tag;
    bad[bad.find(nonce)]='Z';
    assert(!test(bad,p));
    for(auto replace:{"https://www.youtube.com.bad/test.js","https://www.youtube.com/../test.js","https://www.youtube.com/test.js?q=1","https://www.youtube.com:444/test.js","http://www.youtube.com/test.js"}){
        auto t=tag;t.replace(t.find(src),src.size(),replace);assert(!test(t,p));
    }
    for(auto context:{"<!--","<style>","<template>","<textarea>","<script>","<iframe>","<svg>","<noscript>"})
        assert(!test(context+tag,p));
    std::string many;
    for(int i=0;i<13;i++)many+=tag;
    assert(!test(many,p));
    for(unsigned i=0;i<tag.size();++i)assert(!test(tag.substr(0,i),p));
    std::string root="https://www.youtube.com/s/_/ytmainappweb/_/js/k=ytmainappweb.example/am=AaBbCc/";
    auto baseURL=root+"d=1/rs=fixture/m=base";
    auto follow=root+"d=0/exm=base/ed=1/rs=fixture/m=late,app";
    std::string declared="<script src=\""+baseURL+"\" nonce=\""+nonce+"\"></script>";
    assert(test(declared,p)==1&&g.take(baseURL.c_str()));
    assert(!g.take(follow.c_str()));
    g.delivered(baseURL.c_str());
    for(auto bad:{"d=0/exm=base/ed=1/rs=other/m=late,app","d=0/exm=base/ed=1/rs=fixture/m=player","d=0/exm=base/ed=1/rs=fixture/m=app?query=x"})
        assert(!g.take((root+bad).c_str()));
    assert(g.take(follow.c_str()));
    assert(g.take(follow.c_str()));
    assert(!g.take(follow.c_str()));
    std::string sheet="https://www.youtube.com/s/_/ytmainappweb/_/ss/k=ytmainappweb.base.XL/am=abcd/d=0/rs=xyz";
    std::string link="<link rel=\"stylesheet\" href=\""+sheet+"\" nonce=\"independentVALUE123456\">";
    std::string img="https://i.ytimg.com/vi/0ABCdef_h-9/hq720.jpg?sqp=abc==&rs=xyz";
    std::string item="\"https://i.ytimg.com/vi/0ABCdef_h-9/hq720.jpg?sqp=abc==\\u0026rs=xyz\"";
    assert(test(declared+link+item,p)==1&&g.isStyle(sheet.c_str())&&g.thumbCount==1);
    assert(!g.thumbnail(img.c_str()));
    g.delivered(baseURL.c_str());
    assert(g.thumbnail(img.c_str())&&!g.thumbnail((img+"x").c_str()));
    assert(!g.isStyle((sheet+"?x").c_str()));
    for(auto extra:{",img-src 'none'",",style-src 'none'",",default-src 'none'"})
        assert(!test(declared+link+item,p+extra)&&!g.thumbCount&&!g.isStyle(sheet.c_str()));
    for(auto bad:{"watch?v=abcd","vi/0ABCdef_h-9/../hq720.jpg","vi/0ABCdef_h-9/a.mp4","vi/0ABCdef_h-9/hq720.jpg?x=y","vi/0ABCdef_h-9/hq720.jpg?sqp=abc&rs=z&x=x"}){
        assert(test(declared+"\"https://i.ytimg.com/"+bad+"\"",p)&&!g.thumbCount);
    }
    std::string repeated=declared;
    for(int i=0;i<60;i++)repeated+=item;
    assert(test(repeated,p)&&g.thumbCount==1);
    for(int i=0;i<100;i++){
        auto other=item;
        other.replace(other.find("xyz"),3,"id"+std::to_string(i));
        repeated+=other;
    }
    assert(test(repeated,p)&&g.thumbCount==g.maxThumbs);
    assert(g.thumbUsed<=sizeof(g.thumbs));
    std::string packed=declared;
    for(int i=0;i<90;++i){
        auto other=item;
        other.replace(other.find("xyz"),3,std::string(144,'A')+std::to_string(i));
        packed+=other;
    }
    assert(test(packed,p)&&g.thumbCount>32&&g.thumbCount<g.maxThumbs);
    assert(g.thumbUsed<=sizeof(g.thumbs));
    g.booted=true;
    for(unsigned i=0;i<g.thumbCount;++i){
        auto full=img;
        full.replace(full.find("xyz"),3,std::string(144,'A')+std::to_string(i));
        assert(!g.thumbnail(("https://yt3.ggpht.com/"+full.substr(23)).c_str()));
        assert(g.thumbnail(full.c_str())&&!g.thumbnail((full+"a").c_str()));
    }
    // Distinct selectors and tails must stay bound to their original path.
    std::string pa="https://i.ytimg.com/vi/0ABCdef_h-9/hq720.jpg";
    std::string pb="https://i.ytimg.com/vi/1ABCdef_h-9/hq720.jpg";
    auto mixed=declared+"\""+pa+"?sqp=a&rs=X\"\""+pb+"?sqp=b&rs=Y\"\""+pb+"?sqp=a&rs=Z\"";
    assert(test(mixed,p)&&g.thumbCount==3);
    g.booted=true;
    assert(g.thumbOffset[0].selector==g.thumbOffset[2].selector);
    for(auto path:{pa,pb})for(auto opt:{"a","b"})for(auto sig:{"X","Y","Z"}){
        auto url=path+"?sqp="+opt+"&rs="+sig;
        assert(g.thumbnail(url.c_str())==(url==pa+"?sqp=a&rs=X"||url==pb+"?sqp=b&rs=Y"||url==pb+"?sqp=a&rs=Z"));
        for(unsigned j=0;j<url.size();++j)assert(!g.thumbnail(url.substr(0,j).c_str()));
    }
    std::cout<<"PASS shared query storage without mixing hosts, paths, selectors or signatures"<<std::endl;
    std::string chapters=declared;
    for(auto name:{"1000","123456789","15","1234567890","../500","3a1",""})
        chapters+="\"https://i.ytimg.com/vi/0ABCdef_h-9/hqdefault_"+std::string(name)+".jpg\"";
    assert(test(chapters,p)&&g.thumbCount==2);
    g.booted=true;
    assert(g.thumbnail("https://i.ytimg.com/vi/0ABCdef_h-9/hqdefault_1000.jpg"));
    assert(!g.thumbnail("https://i.ytimg.com/vi/0ABCdef_h-9/hqdefault_15.jpg"));
    for(auto name:{"1234567890","../500","3a1",""}){
        assert(test(declared+"\"https://i.ytimg.com/vi/0ABCdef_h-9/hqdefault_"+std::string(name)+".jpg\"",p)&&!g.thumbCount);
    }
    std::cout<<"PASS packed late records, truncation and strictly numeric chapter stills"<<std::endl;
    WebFrame::SheetBudget sheets;
    assert(!sheets.accept(3859993)&&sheets.accept(3859993,true));
    assert(!sheets.accept(sheets.available()+1,true));
    assert(sheets.accept(sheets.available())&&!sheets.accept(1,true));
    std::cout<<"PASS literal image, exact query, MIME path, CSP restrictions, bounded grants and CSS aggregate\n";
    std::string head="https://yt3.ggpht.com/ytc/abcDEFGHIJKLMNOP0123456789abcdef=s68-c-k-c0x00ffffff-no-rj";
    std::string shortPic="https://i.ytimg.com/vi/0ABCdef_h-9/oar2.jpg?sqp=abc&rs=xyz";
    assert(test(declared+"\""+head+"\" \""+shortPic+"\"",p)&&g.thumbCount==2);
    g.delivered(baseURL.c_str());
    assert(g.thumbnail(head.c_str())&&g.thumbnail(shortPic.c_str()));
    assert(!g.thumbnail((head+"?unused").c_str()));
    for(auto invalid:{"https://yt3.ggpht.com.evil.invalid/","https://yt3.ggpht.com/proxy/","http://yt3.ggpht.com/"}){
        assert(test(declared+"\""+invalid+head.substr(head.find("abc"))+"\"",p)&&!g.thumbCount);
    }
    assert(!test(declared+"\""+head+"\"",p+",img-src 'none'")&&!g.thumbCount);
    auto card=head.substr(6)+"-mo";
    assert(test(declared+"\""+card+"\"",p)&&g.thumbCount==1);
    g.delivered(baseURL.c_str());
    assert(g.thumbnail(("https:"+card).c_str())&&!g.thumbnail(("http:"+card).c_str()));
    std::string rootIcon="https://fonts.gstatic.com/s/i/youtube_outline/";
    std::string searchIcon=rootIcon+"search/v17/24px.svg";
    assert(WebFrame::iconURL(searchIcon.c_str()));
    assert(WebFrame::iconURL("https://fonts.gstatic.com/s/i/youtube_outline/yt-logo-updated/v3/24px.svg"));
    assert(!WebFrame::iconURL("https://fonts.gstatic.com/s/i/youtube_outline/yt-logo-updated-extra/v3/24px.svg"));
    assert(WebFrame::iconURL("https://www.gstatic.com/youtube/img/icons/web/youtube_fill/menu/v1/24px.svg"));
    for(unsigned i=0;i<searchIcon.size();++i)assert(!WebFrame::iconURL(searchIcon.substr(0,i).c_str()));
    for(auto bad:{"../search/v1/24px.svg","%2f/v1/24px.svg","search/v2/24px.svg?x=1","menu/v2/24px.svg#frag","menu/v1/24px.js","menu/v1234/24px.svg","menu/v1/360px.svg"})
        assert(!WebFrame::iconURL((rootIcon+bad).c_str()));
    assert(!WebFrame::iconURL("https://fonts.gstatic.com.evil.invalid/s/i/youtube_outline/search/v17/24px.svg"));
    assert(!WebFrame::iconURL("http://fonts.gstatic.com/s/i/youtube_outline/search/v17/24px.svg"));
    std::cout<<"PASS versioned SVG allowlist, host, truncation, extension, query, escape and fragment rejection\n";
    WebFrame::TypedQuery q{};
    char out[1536]{};
    assert(!q.url("hidden",out,sizeof(out)));
    for(char c:std::string("a &?#%z"))q.key(c);
    q.key(8);
    assert(!q.url("hidden",out,sizeof(out)));
    assert(q.url("a &?#%",out,sizeof(out))&&std::string(out)=="https://www.youtube.com/results?search_query=a%20%26%3F%23%25");
    q.key(3);q.key('x');assert(q.url("x",out,sizeof(out)));
    q.key(1);assert(!q.url("x",out,sizeof(out)));
    q={};
    for(int j=0;j<129;++j)q.key('x');
    assert(!q.url(std::string(128,'x').c_str(),out,sizeof(out)));
    std::cout<<"PASS portrait, avatar, exact host, query encoding, edit and injected value denial\n";
    std::cout<<"PASS matching release, execution order, allowed module names, bounded retries\n";
    std::cout<<"PASS one use, policy intersection, nonce, origin, markup contexts, count, truncation\n";
}
