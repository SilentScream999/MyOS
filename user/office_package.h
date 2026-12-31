#ifndef WYZAR_OFFICE_PACKAGE_H
#define WYZAR_OFFICE_PACKAGE_H
#include "zip_archive.h"
#include "zip_deflate.h"

namespace office {
constexpr unsigned limit=8*1024*1024;
constexpr const char* declaration="<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>";
struct Buffer {
    NativeBuffer<char,limit+1> bytes;
    unsigned size=0;
    bool ok=true;
    void clear(){size=0;ok=true;}
    bool reserve(unsigned n){
        if(!ok||n>limit-size)return ok=false;
        unsigned need=size+n+1;
        if(need<=bytes.capacity)return true;
        unsigned next=bytes.capacity?bytes.capacity*2:512;
        if(next<need)next=need;
        return ok=bytes.ensure(next>limit?limit+1:next);
    }
    const char* data()const{return size?bytes.data:"";}
    void append(const char* p,unsigned n){
        if(!reserve(n))return;
        if(n)memcpy(bytes.data+size,p,n);
        size+=n;bytes[size]=0;
    }
    void add(const char* p){append(p,native_length(p));}
    void number(unsigned n){char s[24];native_number(n,s);add(s);}
    void word(unsigned n){char b[2]={(char)n,(char)(n>>8)};append(b,2);}
    void dword(unsigned n){word(n);word(n>>16);}
    void xml(const char* p,unsigned n){
        for(unsigned i=0;i<n;++i){
            switch(p[i]){
                case '<':add("&lt;");break;
                case '>':add("&gt;");break;
                case '&':add("&amp;");break;
                case '"':add("&quot;");break;
                default:append(p+i,1);
            }
        }
    }
};
struct Span {
    const char* p=nullptr;
    unsigned n=0;
    bool is(const char* s)const{
        for(unsigned i=0;i<n;++i)if(!s[i]||p[i]!=s[i])return false;
        return !s[n];
    }
    Span local()const{
        for(unsigned i=0;i<n;++i)if(p[i]==':')return {p+i+1,n-i-1};
        return *this;
    }
    int integer(int max)const{
        if(!n)return -1;
        int result=0;
        for(unsigned i=0;i<n;++i){
            if(p[i]<'0'||p[i]>'9')return -1;
            result=result*10+p[i]-'0';
            if(result>max)return -1;
        }
        return result;
    }
    bool decode(char* out,unsigned cap,unsigned& used)const{
        for(unsigned i=0;i<n;++i){
            unsigned c=(unsigned char)p[i];
            if(c=='&'){
                unsigned j=++i;
                while(i<n&&p[i]!=';')++i;
                if(i==n)return false;
                Span entity{p+j,i-j};
                if(entity.is("lt"))c='<';
                else if(entity.is("gt"))c='>';
                else if(entity.is("amp"))c='&';
                else if(entity.is("quot"))c='"';
                else if(entity.is("apos"))c='\'';
                else if(j<i&&p[j]=='#'){
                    ++j;unsigned base=10;c=0;
                    if(j<i&&p[j]=='x'){base=16;++j;}
                    for(;j<i;++j){
                        unsigned v=p[j]>='0'&&p[j]<='9'?p[j]-'0':
                            p[j]>='a'&&p[j]<='f'?p[j]-'a'+10:p[j]>='A'&&p[j]<='F'?p[j]-'A'+10:99;
                        if(v>=base||c>127)return false;
                        c=c*base+v;
                    }
                }else return false;
            }
            if(used+1>=cap||c>126||(c<32&&c!=9&&c!=10&&c!=13))return false;
            out[used++]=(char)c;
        }
        out[used]=0;return true;
    }
};
// A bounded pull reader. Compare local names, keep original byte offsets for
// parts that can be copied without reserializing vendor-specific properties.
struct Reader {
    const char* p;
    unsigned end,pos=0,start=0,depth=0;
    bool ok=true,closing=false,empty=false,root=false;
    Span name,content,stack[64],keys[48],values[48];
    unsigned attrs=0;
    Reader(Span s):p(s.p),end(s.n){}
    Reader(const Buffer& b):p(b.data()),end(b.size){
        if(end>=3&&(unsigned char)p[0]==239&&(unsigned char)p[1]==187&&(unsigned char)p[2]==191)pos=3;
    }
    bool fail(){ok=false;return false;}
    void skip(){while(pos<end&&p[pos]<=' ')++pos;}
    Span token(){
        unsigned at=pos;
        while(pos<end&&p[pos]>' '&&p[pos]!='='&&p[pos]!='>'&&p[pos]!='/')++pos;
        return {p+at,pos-at};
    }
    Span attr(const char* key)const{
        for(unsigned i=0;i<attrs;++i)if(keys[i].is(key))return values[i];
        return {};
    }
    bool next(){
        attrs=0;closing=empty=false;name=content={};
        while(pos<end){
            start=pos;
            if(p[pos]!='<'){
                while(pos<end&&p[pos]!='<')++pos;
                content={p+start,pos-start};
                if(depth)return true;
                for(unsigned i=0;i<content.n;++i)if(content.p[i]>' ')return fail();
                content={};continue;
            }
            if(++pos==end)return fail();
            if(p[pos]=='?'||(end-pos>=3&&Span{p+pos,3}.is("!--"))){
                bool comment=p[pos]=='!';
                pos+=comment?3:1;
                while(pos<end&&!(p[pos]=='>'&&p[pos-1]==(comment?'-':'?')&&(!comment||p[pos-2]=='-')))++pos;
                if(pos==end)return fail();
                ++pos;continue;
            }
            if(p[pos]=='!')return fail();
            if(p[pos]=='/'){closing=true;++pos;}
            Span full=token();name=full.local();
            if(!name.n)return fail();
            skip();
            while(pos<end&&p[pos]!='>'&&p[pos]!='/'){
                if(closing||attrs>=48)return fail();
                keys[attrs]=token();skip();
                if(pos>=end||p[pos++]!='=')return fail();
                skip();
                if(pos>=end||(p[pos]!='\''&&p[pos]!='"'))return fail();
                char q=p[pos++];unsigned at=pos;
                while(pos<end&&p[pos]!=q)++pos;
                if(pos==end)return fail();
                values[attrs++]={p+at,pos-at};++pos;skip();
            }
            if(pos<end&&p[pos]=='/'){empty=true;++pos;}
            if(pos>=end||p[pos++]!='>')return fail();
            if(closing){
                if(empty||!depth)return fail();
                Span old=stack[--depth];
                if(old.n!=full.n)return fail();
                for(unsigned i=0;i<old.n;++i)if(old.p[i]!=full.p[i])return fail();
            }else{
                if(!depth){if(root)return fail();root=true;}
                if(depth==64)return fail();
                if(!empty)stack[depth++]=full;
            }
            return true;
        }
        if(depth||!root)ok=false;
        return false;
    }
};
static ZipArchive archive;
static NativeBuffer<char,limit> compressed;
static NativeBuffer<ZipDeflater,1> deflater;
static Buffer output,xml;
struct Part {
    char path[256];
    Buffer body;
    unsigned offset,crc,packed;
};
struct Package {
    Part parts[256];
    unsigned count=0;
    void clear(){
        for(unsigned i=0;i<count;++i)parts[i].body.bytes.reset();
        count=0;
    }
    Buffer* find(const char* name){
        for(unsigned i=0;i<count;++i)if(tool_equal(name,parts[i].path))return &parts[i].body;
        return nullptr;
    }
    Buffer& add(const char* name){
        Part& entry=parts[count++];
        native_copy(entry.path,256,name);entry.body.clear();
        return entry.body;
    }
    bool load(const char* path){
        clear();
        if(!archive.open(path))return false;
        while(archive.indexing)archive.step(64);
        bool valid=archive.ready&&archive.count<=256&&archive.total<=limit;
        for(unsigned i=0;valid&&i<archive.count;++i){
            const auto& e=archive.entries[i];
            if(e.directory)continue;
            Buffer& b=add(e.name);
            valid=b.reserve(e.size)&&compressed.ensure(e.compressed+1,false)
                &&archive.read(e.data_offset,compressed.data,e.compressed);
            if(!valid)break;
            if(e.method==8)valid=archive_inflate(b.bytes.data,e.size+1,compressed.data,e.compressed)==(int)e.size;
            else memcpy(b.bytes.data,compressed.data,e.size);
            b.size=e.size;b.bytes[b.size]=0;
            valid=valid&&(~zip_crc_update(~0u,(uint8_t*)b.data(),b.size)==e.crc);
        }
        archive.close();
        return valid&&find("[Content_Types].xml")&&find("_rels/.rels");
    }
    void init(bool word){
        clear();
        Buffer& types=add("[Content_Types].xml");
        types.add(declaration);
        types.add("<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
            "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
            "<Default Extension=\"xml\" ContentType=\"application/xml\"/>");
        types.add(word?
            "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>":
            "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
            "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>");
        types.add("</Types>");
        Buffer& rel=add("_rels/.rels");
        rel.add(declaration);
        rel.add("<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
            "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"");
        rel.add(word?"word/document.xml":"xl/workbook.xml");
        rel.add("\"/></Relationships>");
    }
    bool save(const char* path){
        if(!deflater.ensure(1))return false;
        output.clear();
        unsigned directory=0;
        for(int pass=0;pass<2;++pass){
            if(pass)directory=output.size;
            for(unsigned i=0;i<count;++i){
                Part& entry=parts[i];
                Buffer& b=entry.body;
                if(!b.ok||!output.ok)return false;
                if(pass){output.dword(0x02014b50);output.word(20);}
                else{
                    entry.offset=output.size;
                    entry.crc=~zip_crc_update(~0u,(const uint8_t*)b.data(),b.size);
                    output.dword(0x04034b50);
                }
                output.word(20);output.word(0);output.word(8);
                output.word(0);output.word(33);
                output.dword(entry.crc);output.dword(pass?entry.packed:0);output.dword(b.size);
                output.word(native_length(entry.path));output.word(0);
                if(pass){
                    output.word(0);output.word(0);output.word(0);output.dword(0);output.dword(entry.offset);
                }
                output.add(entry.path);
                if(pass)continue;
                unsigned from=output.size,at=0;
                do{
                    unsigned n=b.size-at;
                    if(n>ZipDeflater::chunk)n=ZipDeflater::chunk;
                    unsigned bytes=deflater[0].encode((const uint8_t*)b.data()+at,n,at+n==b.size);
                    if(!bytes)return false;
                    output.append((const char*)deflater[0].encoded,bytes);
                    if(!output.ok)return false;
                    at+=n;
                }while(at<b.size);
                entry.packed=output.size-from;
                for(int j=0;j<4;++j)output.bytes[entry.offset+18+j]=(char)(entry.packed>>(8*j));
            }
        }
        unsigned size=output.size-directory;
        output.dword(0x06054b50);output.dword(0);output.word(count);output.word(count);
        output.dword(size);output.dword(directory);output.word(0);
        return output.ok&&sys_replace(path,output.data(),output.size)==0;
    }
};
static Package first,second;
static Package *current=&first,*incoming=&second;
static void accept(){
    auto old=current;current=incoming;incoming=old;incoming->clear();
}
static void swap_buffer(Buffer& a,Buffer& b){Buffer tmp=a;a=b;b=tmp;}
}
#endif
