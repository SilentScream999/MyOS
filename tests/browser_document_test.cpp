#include "user/browser/media.h"
#include <zlib.h>
#include <cassert>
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
int main(){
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
