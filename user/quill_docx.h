#pragma once
#include "office_xml.h"

namespace word {
using namespace office;
struct Paragraph { unsigned first,last,at,size,props,bytes; };
struct Document {
    NativeBuffer<Paragraph,CAP+1> paragraphs;
    unsigned count=0,head=0,tail=0;
    char original[CAP+1];
    uint16_t ids[CAP+1];
    bool complex=false;
    bool parse(const Buffer& b,unsigned& used){
        Reader r(b);
        unsigned start=0,at=0,style=0,active=0;
        rich::next->reset();
        rich::Run run{};
        unsigned props=0,bytes=0,align=0;
        auto record=[&](unsigned from){
            run.style.align=align;
            run.paragraph=props?count+1:0;
            run.style.flags=(run.style.flags&8)|style;
            int id=rich::next->add(run);
            if(id<0)return false;
            for(unsigned i=from;i<used;++i)ids[i]=id;
            return true;
        };
        bool body=false,para=false,reading=false;
        count=head=tail=used=0;complex=false;
        auto put=[&](const char* s){
            unsigned n=native_length(s);
            if(n>CAP-used)return false;
            memcpy(original+used,s,n);used+=n;return record(used-n);
        };
        auto format=[&](unsigned value){
            if(value==active)return true;
            if((active&4)&&!put("++"))return false;
            if((active&2)&&!put("__"))return false;
            if((active&1)&&!put("**"))return false;
            active=value;
            return (!(active&1)||put("**"))&&(!(active&2)||put("__"))&&(!(active&4)||put("++"));
        };
        while(r.next()){
            if(r.content.n){
                if(reading){
                    if(!format(style))return false;
                    unsigned from=used;
                    if(!r.content.decode(original,CAP+1,used)||!record(from))return false;
                }
                continue;
            }
            auto tag=r.name;
            if(tag.is("body")){
                body=!r.closing;
                if(body)head=r.pos;else if(!tail)tail=r.start;
                continue;
            }
            if(!body)continue;
            if(tag.is("sectPr")&&!para&&!r.closing)tail=r.start;
            if(para&&tag.is("pPr")){
                if(!r.closing)props=r.start;
                if(r.closing||r.empty)bytes=r.pos-props;
            }
            if(para&&tag.is("rPr")){
                if(!r.closing)run.start=r.start;
                if(r.closing||r.empty)run.bytes=r.pos-run.start;
            }
            if(tag.is("p")){
                if(!r.closing){
                    if(para||tail)return false;
                    if(count){
                        if(used==CAP)return false;
                        original[used++]='\n'; // preceding paragraph already assigned its end style
                    }
                    start=r.start;at=used;para=true;props=bytes=align=style=0;run={};
                }
                if(r.closing||r.empty){
                    if(!para||!format(0))return false;
                    if(count==paragraphs.capacity&&!paragraphs.ensure(count<32?64:count>CAP/2?CAP+1:count*2))return false;
                    paragraphs[count++]={start,r.pos,at,used-at,props,bytes};
                    if(at<used&&align&&rich::next->runs[ids[at]].style.align!=align){
                        auto first=rich::next->runs[ids[at]];first.style.align=align;
                        int id=rich::next->add(first);if(id<0)return false;ids[at]=id;
                    }
                    run.style.align=align;
                    run.paragraph=props?count:0;
                    int id=rich::next->add(run);if(id<0)return false;ids[used]=id;
                    para=false;
                }
            }else if(tag.is("t"))reading=para&&!r.closing&&!r.empty;
            else if(!r.closing){
                Span val=r.attr("w:val");
                bool on=!val.is("false")&&!val.is("0")&&!val.is("none");
                if(tag.is("r")){style=0;run={};}
                else if(tag.is("jc"))align=alignment(val);
                else if(tag.is("rFonts")){
                    auto name=r.attr("w:ascii");
                    read_family(run.style,name.n?name:r.attr("w:hAnsi"));
                }
                else if(tag.is("color"))run.style.ink=rgb(val);
                else if(tag.is("shd"))run.style.fill=rgb(r.attr("w:fill"));
                else if(tag.is("highlight")){
                    const char* names[]={"yellow","green","cyan","magenta","blue","red","darkBlue","darkCyan","darkGreen","darkMagenta","darkRed","darkYellow","darkGray","lightGray","black","white"};
                    const uint32_t colors[]={0xffff00,0x00ff00,0x00ffff,0xff00ff,0x0000ff,0xff0000,0x000080,0x008080,0x008000,0x800080,0x800000,0x808000,0x808080,0xc0c0c0,0,0xffffff};
                    for(int k=0;k<16;++k)if(val.is(names[k]))run.style.fill=0xff000000|colors[k];
                }
                else if(tag.is("sz")&&val.integer(3276)>0)run.style.size=val.integer(3276);
                else if(tag.is("strike")&&on)run.style.flags|=8;
                else if(tag.is("b")&&on)style|=1;
                else if(tag.is("i")&&on)style|=2;
                else if(tag.is("u")&&on)style|=4;
                else if(para&&tag.is("pStyle")){
                    if(val.is("Title")||val.is("Heading1")){if(!put("# "))return false;}
                    else if(val.is("Heading2")){if(!put("## "))return false;}
                    else if(val.is("Quote")){if(!put("> "))return false;}
                    // Other paragraph style names are retained in the original pPr.
                }else if(para&&tag.is("tab")){if(!put("\t"))return false;}
                else if(para&&(tag.is("br")||tag.is("cr"))){complex=true;if(!put("\n"))return false;}
                else if(tag.is("tbl")||tag.is("drawing")||tag.is("hyperlink")||tag.is("numPr")||
                        tag.is("object")||tag.is("pict")||tag.is("fldChar")||tag.is("del")||
                        tag.is("ins")||tag.is("sdt")||tag.is("altChunk"))complex=true;
            }
        }
        if(!count)ids[0]=0;
        original[used]=0;
        return r.ok&&head&&tail>=head&&!para;
    }
};
static Document docs[2];
static int index=0;
static char protected_path[256];
static void reset(){
    rich::pool->reset();memset(rich::ids,0,sizeof(rich::ids));rich::pending=CAP+1;
    current->clear();protected_path[0]=0;
}
static bool open(const char* path,char* out,unsigned& size){
    if(!incoming->load(path))return false;
    Buffer* main=incoming->find("word/document.xml");
    Document& next=docs[1-index];
    if(!main||!next.parse(*main,size))return false;
    memcpy(out,next.original,size+1);
    memcpy(rich::ids,next.ids,2*(size+1));rich::pending=CAP+1;
    auto old=rich::pool;rich::pool=rich::next;rich::next=old;
    index=1-index;accept();
    native_copy(protected_path,256,next.complex?path:"");
    return true;
}
static void properties(Buffer& b,const rich::Run& run,unsigned flags,const char* block,const char* raw){
    auto st=run.style;
    auto changed=[&](int field){return (run.changed&(1<<field))!=0;};
    unsigned diff=raw&&run.bytes?(st.flags^flags):7;
    b.add("<w:rPr>");
    if(raw&&run.bytes)retain_children(b,{raw+run.start,run.bytes},[&](Span tag){
        return ((diff&1)&&tag.is("b"))||((diff&2)&&tag.is("i"))||((diff&4)&&tag.is("u"))||
            (changed(fmt::Strike)&&tag.is("strike"))||
            (changed(fmt::Family)&&tag.is("rFonts"))||
            (changed(fmt::Size)&&(tag.is("sz")||tag.is("szCs")))||
            (changed(fmt::Foreground)&&tag.is("color"))||
            (changed(fmt::Background)&&(tag.is("highlight")||tag.is("shd")));
    });
    if(!raw||changed(fmt::Family)){
        const char* name=st.unavailable[0]?st.unavailable:fmt::family_name(st.family);
        b.add("<w:rFonts w:ascii=\"");b.xml(name,native_length(name));
        b.add("\" w:hAnsi=\"");b.xml(name,native_length(name));b.add("\"/>");
    }
    if(flags&diff&1)b.add("<w:b/>");
    if(flags&diff&2)b.add("<w:i/>");
    if(flags&diff&4)b.add("<w:u w:val=\"single\"/>");
    if((!raw||changed(fmt::Strike))&&(st.flags&8))b.add("<w:strike/>");
    if((!raw||changed(fmt::Foreground))&&st.ink){
        b.add("<w:color w:val=\"");hex(b,st.ink);b.add("\"/>");
    }else if(!st.ink&&block&&block[0]=='Q')b.add("<w:color w:val=\"715598\"/>");
    if((!raw||changed(fmt::Size))&&st.size){
        b.add("<w:sz w:val=\"");b.number(st.size);b.add("\"/>");
    }else if(!st.size&&block&&block[0]!='Q')b.add(block[7]=='1'?"<w:sz w:val=\"40\"/>":"<w:sz w:val=\"32\"/>");
    else if(!raw&&!st.size)b.add("<w:sz w:val=\"24\"/>");
    if((!raw||changed(fmt::Background))&&st.fill){
        b.add("<w:shd w:val=\"clear\" w:fill=\"");hex(b,st.fill);b.add("\"/>");
    }
    b.add("</w:rPr>");
}
static void paragraph(Buffer& b,const char* s,unsigned n,const uint16_t* ids,const char* raw,Span props){
    const auto& first=rich::pool->runs[*ids];
    const char* base=s;
    const char* style=nullptr;
    if(n>=3&&Span{s,3}.is("## ")){style="Heading2";s+=3;n-=3;}
    else if(n>=2&&Span{s,2}.is("# ")){style="Heading1";s+=2;n-=2;}
    else if(n>=2&&Span{s,2}.is("> ")){style="Quote";s+=2;n-=2;}
    b.add("<w:p>");
    ids+=s-base;
    if(style||props.n||first.style.align){
        b.add("<w:pPr>");
        bool keepStyle=false;
        if(props.n){
            Reader original(props);
            while(original.next())if(original.name.is("pStyle")&&!original.closing){
                auto v=original.attr("w:val");
                if(style)keepStyle=v.is(style)||(v.is("Title")&&style[0]=='H'&&style[7]=='1');
                else keepStyle=!v.is("Title")&&!v.is("Heading1")&&!v.is("Heading2")&&!v.is("Quote");
                break;
            }
        }
        if(style&&!keepStyle){b.add("<w:pStyle w:val=\"");b.add(style);b.add("\"/>");}
        if(props.n)retain_children(b,props,[&](Span tag){
            return (!keepStyle&&tag.is("pStyle"))||(tag.is("jc")&&(first.changed&(1<<fmt::Align)));
        });
        if(first.style.align&&(!props.n||(first.changed&(1<<fmt::Align)))){
            b.add("<w:jc w:val=\"");b.add(direction(first.style.align));b.add("\"/>");
        }
        b.add("</w:pPr>");
    }
    unsigned flags=0;
    for(unsigned i=0;i<n;){
        unsigned begin=i,bit=0;
        while(i<n&&s[i]!='\t'){
            if(i>begin&&ids[i]!=ids[begin])break;
            if(i+1<n&&s[i]==s[i+1]){
                bit=s[i]=='*'?1:s[i]=='_'?2:s[i]=='+'?4:0;
                if(bit&&!(flags&bit)){
                    bool paired=false;
                    for(unsigned j=i+2;j+1<n;++j)if(s[j]==s[i]&&s[j+1]==s[i]){paired=true;break;}
                    if(!paired)bit=0;
                }
                if(bit)break;
            }
            ++i;
        }
        if(i>begin){
            b.add("<w:r>");properties(b,rich::pool->runs[ids[begin]],flags,style,raw);
            b.add("<w:t xml:space=\"preserve\">");b.xml(s+begin,i-begin);b.add("</w:t></w:r>");
        }
        if(bit){flags^=bit;i+=2;}
        else if(i<n&&s[i]=='\t'){
            b.add("<w:r>");properties(b,rich::pool->runs[ids[i]],flags,style,raw);
            b.add("<w:tab/></w:r>");++i;
        }
    }
    b.add("</w:p>");
}
static bool save(const char* path,const char* source,unsigned n){
    if(protected_path[0]&&tool_equal(path,protected_path))return false;
    auto& d=docs[index];
    Buffer* main=current->find("word/document.xml");
    bool retain=main&&!d.complex;
    if(!retain){
        incoming->init(true);
        main=&incoming->add("word/document.xml");
    }
    xml.clear();
    if(retain)xml.append(main->data(),d.head);
    else{
        xml.add(declaration);
        xml.add("<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body>");
    }
    unsigned at=0,line=0;
    for(;;){
        unsigned end=at;
        while(end<n&&source[end]!='\n')++end;
        unsigned size=end-at;
        if(size&&source[end-1]=='\r')--size;
        bool same=false;Span props{};
        unsigned sourcePara=rich::pool->runs[rich::ids[at]].paragraph;
        unsigned original=sourcePara?sourcePara-1:line;
        if(retain&&original<d.count){
            const auto& p=d.paragraphs[original];
            same=p.size==size&&same_bytes(source+at,d.original+p.at,size);
            if(sourcePara&&p.bytes)props={main->data()+p.props,p.bytes};
            for(unsigned j=0;same&&j<=size;++j)same=rich::ids[at+j]==d.ids[p.at+j];
            if(same)xml.append(main->data()+p.first,p.last-p.first);
        }
        if(!same)paragraph(xml,source+at,size,rich::ids+at,retain?main->data():nullptr,props);
        if(end==n)break;
        at=end+1;++line;
    }
    if(retain)xml.append(main->data()+d.tail,main->size-d.tail);
    else xml.add("<w:sectPr/></w:body></w:document>");
    if(!xml.ok)return false;
    swap_buffer(xml,*main);
    bool result=(retain?current:incoming)->save(path);
    swap_buffer(xml,*main);
    return result;
}
}
