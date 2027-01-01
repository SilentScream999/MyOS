#include "user/browser/media.h"
#include <zlib.h>
#include "user/browser/webcore/PageWire.h"
#include <cassert>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>
#include <cstdio>
static std::vector<unsigned char> gzip(const std::string& data){
    z_stream s{};
    assert(deflateInit2(&s,1,Z_DEFLATED,31,8,Z_DEFAULT_STRATEGY)==Z_OK);
    std::vector<unsigned char> bytes(compressBound(data.size())+64);
    s.next_in=(Bytef*)data.data();s.avail_in=data.size();
    s.next_out=bytes.data();s.avail_out=bytes.size();
    assert(deflate(&s,Z_FINISH)==Z_STREAM_END);
    bytes.resize(bytes.size()-s.avail_out);deflateEnd(&s);return bytes;
}
static void scriptLimits(){
    using namespace WebFrame;
    static_assert(resourceLimit(Script)==4*1024*1024&&resourceLimit(PublicScript)==maxScript);
    static_assert(maxBundle==20*maxResource&&maxScriptTotal==12*1024*1024);
    ScriptBudget page;
    assert(!page.accept(maxScript+1,false)&&!page.accept(maxBundle+1,true));
    assert(!page.accept(UINT32_MAX,true)&&page.spent==0);
    assert(page.accept(2*1024*1024,false)&&page.accept(maxBundle,true));
    assert(!page.available(true)&&!page.accept(1,false));
    page={};
    assert(page.accept(maxScript+1,true)&&!page.accept(maxScript+1,true));
    assert(page.accept(maxScript,false)&&!page.accept(maxScript,false));
    page={};
    assert(page.accept(maxScript,false)&&page.available(true)==maxScriptTotal-maxScript);
    std::vector<unsigned char> out(maxBundle+3,0xa5);
    auto source=gzip(std::string(maxBundle,'w'));
    auto original=source;
    auto run=[&](unsigned cap, BrowserGzipResult expected){
        unsigned n=source.size();
        assert(browser_gzip_into(reinterpret_cast<const char*>(source.data()),&n,cap,out.data()+1)==expected);
        assert(out.front()==0xa5&&out.back()==0xa5);
        if(expected==BROWSER_GZIP_OK)assert(n==maxBundle&&out[n]== 'w'&&out[n+1]==0);
        else assert(n==source.size());
    };
    run(maxBundle+1,BROWSER_GZIP_OK);
    run(maxBundle,BROWSER_GZIP_LIMIT);
    assert(source==original);
    source[source.size()-7]^=1;
    run(maxBundle+1,BROWSER_GZIP_INVALID);
    source.resize(source.size()-10);
    run(maxBundle+1,BROWSER_GZIP_INVALID);
    puts("PASS large script exact fit, overflow, bad CRC, truncation, one large per document and cumulative limit");
}

static void sheetLimits(){
    scriptLimits();
    using namespace WebFrame;
    static_assert(resourceLimit(Style)==maxSheet && resourceLimit(PublicStyle)==maxSheet);
    static_assert(resourceLimit(Image)==2*1024*1024 && resourceLimit(Script)==maxScript);
    static_assert(resourceLimit(PublicData)==maxResource);
    SheetBudget page;
    assert(!page.accept(UINT32_MAX) && !page.accept(maxSheet+1));
    assert(page.accept(0) && page.accept(2436016));
    auto resumed=page;
    assert(!resumed.accept(resumed.available()+1));
    assert(resumed.accept(maxSheets-2436016) && !resumed.accept(1));
    assert(page.available()==maxSheets-2436016);
    std::vector<char> bytes(maxSheet+1);
    std::vector<uint8_t> scratch(maxSheet+1);
    auto decode=[&](const auto& input,unsigned limit,BrowserGzipResult expected){
        unsigned length=input.size();
        assert(length<=limit);
        std::copy(input.begin(),input.end(),bytes.begin());
        assert(browser_gzip_decode(bytes.data(),&length,limit+1,scratch.data())==expected);
        if(expected==BROWSER_GZIP_OK)assert(length==limit && !bytes[length]);
        else assert(length==input.size() && !memcmp(bytes.data(),input.data(),length));
    };
    auto body=gzip(std::string(maxSheet,'x'));
    decode(body,maxSheet,BROWSER_GZIP_OK);
    decode(body,maxSheet-1,BROWSER_GZIP_LIMIT);
    decode(body,page.available(),BROWSER_GZIP_LIMIT);
    auto extra=gzip("x");
    body.insert(body.end(),extra.begin(),extra.end());
    decode(body,maxSheet,BROWSER_GZIP_LIMIT);
    body.resize(body.size()-extra.size());
    body.back()^=1;
    decode(body,maxSheet,BROWSER_GZIP_INVALID);
    body.pop_back();
    decode(body,maxSheet,BROWSER_GZIP_INVALID);
    puts("PASS: paired CSS limits, exact gzip fit, expansion, concatenation, CRC and truncation");
}
int main(){
    sheetLimits();
    std::string html="<body style='background:#247859'>Early content";
    html+=std::string(150000,'x');html+="<p>Tail</p></body>";
    auto bytes=gzip(html),member=gzip("second member");
    bytes.insert(bytes.end(),member.begin(),member.end());
    for(unsigned fragment:{1u,3u,17u,4096u}){
        std::vector<char> out(html.size()+100);
        BrowserDocument doc{};assert(browser_document_init(&doc,out.data(),out.size(),1));
        unsigned at=0;
        while(at<bytes.size()){
            unsigned count=std::min<unsigned>(fragment,bytes.size()-at);
            assert(browser_document_write(&doc,bytes.data()+at,count,0)==0);at+=count;
        }
        assert(doc.size==html.size()+13 && doc.members==2 && !doc.finished);
        assert(std::string(out.data(),doc.size)==html+"second member");
        assert(browser_document_write(&doc,nullptr,0,1)==1);
        browser_document_close(&doc);
    }
    for(int mode=0;mode<4;++mode){
        std::vector<char> out(html.size()+100);
        auto encoded=gzip(html);
        if(mode==0)encoded.pop_back();
        if(mode==1)encoded[encoded.size()-8]^=1;
        if(mode==2)encoded.push_back(42);
        BrowserDocument doc{};
        assert(browser_document_init(&doc,out.data(),mode==3?html.size():out.size(),1));
        assert(browser_document_write(&doc,encoded.data(),encoded.size(),1)<0);
        browser_document_close(&doc);
    }
    std::vector<char> out(html.size()+1);
    BrowserDocument doc{};assert(browser_document_init(&doc,out.data(),out.size(),0));
    assert(browser_document_write(&doc,html.data(),50,0)==0 && doc.size==50 && !doc.finished);
    assert(browser_document_write(&doc,html.data()+50,html.size()-50,1)==1);
    assert(std::string(out.data(),doc.size)==html);browser_document_close(&doc);
    auto encoded=gzip(html);
    assert(browser_document_init(&doc,out.data(),out.size(),1));
    assert(browser_document_write(&doc,encoded.data(),encoded.size()-8,0)==0);
    assert(doc.size>40 && !doc.finished); // Pixels can precede the gzip trailer.
    assert(browser_document_write(&doc,encoded.data()+encoded.size()-8,8,1)==1);
    assert(doc.size==html.size());browser_document_close(&doc);
    puts("PASS: incremental identity/gzip HTML, split members, early decoded bytes, CRC/truncation/trailing-data errors and limits");
}
