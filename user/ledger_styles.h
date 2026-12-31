#pragma once
#include "office_xml.h"

namespace excel {
using namespace office;
constexpr int limitStyles=4096;
struct Format {
    fmt::Style style;
    int base,font,fill,border;
    Span raw;
};
struct Styles {
    Span fonts[limitStyles],fills[limitStyles],borders[limitStyles];
    Format formats[limitStyles];
    int nf,nc,nb,original,size;
    void reset(){
        nf=1;nc=2;nb=1;original=size=1;
        fonts[0]=fills[0]=fills[1]=borders[0]={};
        formats[0]={};
    }
    static int id(Span attr){return attr.n?attr.integer(65535):0;}
    bool parse(Buffer* src){
        reset();
        if(!src)return true;
        nf=nc=nb=size=0;
        Reader r(*src);
        while(r.next()){
            if(r.closing||!r.name.n||r.depth+unsigned(r.empty)!=3)continue;
            auto parent=r.stack[1].local();
            if(parent.is("fonts")&&r.name.is("font")){
                if(nf==limitStyles)return false;
                fonts[nf++]=element(r);
            }else if(parent.is("fills")&&r.name.is("fill")){
                if(nc==limitStyles)return false;
                fills[nc++]=element(r);
            }else if(parent.is("borders")&&r.name.is("border")){
                if(nb==limitStyles)return false;
                borders[nb++]=element(r);
            }else if(parent.is("cellXfs")&&r.name.is("xf")){
                if(size==limitStyles)return false;
                Format& f=formats[size];f={};f.base=size++;
                f.font=id(r.attr("fontId"));f.fill=id(r.attr("fillId"));f.border=id(r.attr("borderId"));
                if(f.font<0||f.font>=nf||f.fill<0||f.fill>=nc||f.border<0||f.border>=nb)return false;
                f.style.number=id(r.attr("numFmtId"));f.raw=element(r);
                Reader a(f.raw);
                while(a.next())if(a.name.is("alignment")&&!a.closing)f.style.align=alignment(a.attr("horizontal"));
                Reader font(fonts[f.font]);
                while(font.next()){
                    auto val=font.attr("val");
                    if(font.closing||val.is("0")||val.is("false")||val.is("none"))continue;
                    if(font.name.is("b"))f.style.flags|=1;
                    if(font.name.is("i"))f.style.flags|=2;
                    if(font.name.is("u"))f.style.flags|=4;
                    if(font.name.is("strike"))f.style.flags|=8;
                    if(font.name.is("sz")){
                        unsigned n=0;
                        while(n<val.n&&val.p[n]!='.')++n;
                        int whole=Span{val.p,n}.integer(409);
                        if(whole>0)f.style.size=2*whole+(n+1<val.n&&val.p[n+1]>='5');
                    }
                    if(font.name.is("name"))read_family(f.style,val);
                    if(font.name.is("color"))f.style.ink=rgb(font.attr("rgb"));
                }
                Reader fill(fills[f.fill]);
                while(fill.next())if(fill.name.is("fgColor"))f.style.fill=rgb(fill.attr("rgb"));
                Reader edge(borders[f.border]);
                while(edge.next())if(edge.attr("style").n)f.style.border=1;
            }
        }
        original=size;
        return size>0&&r.ok;
    }
    int derive(int index,fmt::Choice choice){
        Format f=formats[index];
        f.style.set(choice.field,choice.value);
        for(int i=0;i<size;++i)if(formats[i].base==f.base&&formats[i].style==f.style)return i;
        if(size==limitStyles)return -1;
        formats[size]=f;return size++;
    }
};
static Styles catalogs[2];
static Styles *styles=catalogs,*loading=catalogs+1;
static void base_styles(Buffer& b){
    b.add(declaration);
    b.add("<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
          "<fonts count=\"1\"><font><sz val=\"11\"/><name val=\"Selawik\"/></font></fonts>"
          "<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill></fills>"
          "<borders count=\"1\"><border/></borders>"
          "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
          "<cellXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/></cellXfs>"
          "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles></styleSheet>");
}
static void attribute(Buffer& b,const char* name,int n){
    b.add(" ");b.add(name);b.add("=\"");b.number(n);b.add("\"");
}
static void copy_attr(Buffer& b,Reader& r,unsigned i){
    b.add(" ");b.append(r.keys[i].p,r.keys[i].n);b.add("=");
    b.append(r.values[i].p-1,r.values[i].n+2);
}
static void font_xml(Buffer& b,Span raw,fmt::Style old,fmt::Style st){
    b.add("<font>");
    const char* flags[]={"b","i","u","strike"};
    retain_children(b,raw,[&](Span tag){
        for(int i=0;i<4;++i)if(tag.is(flags[i])&&((st.flags^old.flags)&(1<<i)))return true;
        if(st.family!=old.family&&(tag.is("name")||tag.is("scheme")||tag.is("family")||tag.is("charset")))return true;
        return (tag.is("color")&&st.ink!=old.ink)||(tag.is("sz")&&st.size!=old.size);
    });
    for(int i=0;i<4;++i)if((st.flags&~old.flags)&(1<<i)){b.add("<");b.add(flags[i]);b.add("/>");}
    if(st.family!=old.family||!raw.n){
        b.add("<name val=\"");b.add(fmt::family_name(st.family));b.add("\"/>");
    }
    if(st.ink!=old.ink&&st.ink){b.add("<color rgb=\"FF");hex(b,st.ink);b.add("\"/>");}
    if(st.size!=old.size||!raw.n){
        char pts[12];fmt::point_text(st.size?st.size:22,pts);
        b.add("<sz val=\"");b.add(pts);b.add("\"/>");
    }
    b.add("</font>");
}
static void xf_xml(Buffer& b,const Format& f,int font,int fill,int border){
    auto old=styles->formats[f.base].style;
    Reader r(f.raw);b.add("<xf");
    if(r.next())for(unsigned i=0;i<r.attrs;++i){
        Span k=r.keys[i];
        if(k.is("fontId")||k.is("borderId")||k.is("fillId")||k.is("numFmtId")||
           k.is("applyFont")||k.is("applyFill")||k.is("applyBorder")||k.is("applyNumberFormat")||k.is("applyAlignment"))continue;
        copy_attr(b,r,i);
    }
    if(!f.raw.n)attribute(b,"xfId",0);
    attribute(b,"fontId",font);attribute(b,"fillId",fill);attribute(b,"borderId",border);
    attribute(b,"numFmtId",f.style.number);
    b.add(" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyNumberFormat=\"1\" applyAlignment=\"1\">");
    if(old.align!=f.style.align){
        b.add("<alignment");
        while(r.next())if(!r.closing&&r.name.is("alignment"))
            for(unsigned i=0;i<r.attrs;++i)if(!r.keys[i].is("horizontal"))copy_attr(b,r,i);
        if(f.style.align){b.add(" horizontal=\"");b.add(direction(f.style.align));b.add("\"");}
        b.add("/>");
    }
    retain_children(b,f.raw,[&](Span tag){return tag.is("alignment")&&old.align!=f.style.align;});
    b.add("</xf>");
}
// Append style records without renumbering existing references anywhere in the package.
static bool render_styles(Buffer& out,Buffer& src){
    static Buffer additions[4];
    for(auto& b:additions)b.clear();
    int counts[]={styles->nf,styles->nc,styles->nb,styles->size};
    const char* names[]={"fonts","fills","borders","cellXfs"};
    for(int i=styles->original;i<styles->size;++i){
        auto& f=styles->formats[i];auto st=f.style,old=styles->formats[f.base].style;
        int font=f.font,fill=f.fill,border=f.border;
        if(st.family!=old.family||st.size!=old.size||st.ink!=old.ink||st.flags!=old.flags){
            font=counts[0]++;
            font_xml(additions[0],styles->fonts[f.font],old,st);
        }
        if(st.fill!=old.fill){
            fill=0;
            if(st.fill){
                fill=counts[1]++;
                auto& b=additions[1];
                b.add("<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FF");hex(b,st.fill);
                b.add("\"/><bgColor indexed=\"64\"/></patternFill></fill>");
            }
        }
        if(st.border!=old.border){
            border=0;
            if(st.border){
                border=counts[2]++;
                additions[2].add("<border><left style=\"thin\"/><right style=\"thin\"/><top style=\"thin\"/><bottom style=\"thin\"/></border>");
            }
        }
        xf_xml(additions[3],f,font,fill,border);
    }
    Reader r(src);unsigned start=0,seen=0;out.clear();
    while(r.next()){
        if(r.closing||r.depth!=2||!r.name.n)continue;
        for(int k=0;k<4;++k)if(r.name.is(names[k])){
            if(!additions[k].ok||counts[k]>limitStyles)return false;
            seen|=1<<k;
            out.append(r.p+start,r.start-start);
            out.add("<");out.add(names[k]);attribute(out,"count",counts[k]);out.add(">");
            unsigned first=r.pos;
            element(r);
            out.append(r.p+first,r.start-first);
            out.append(additions[k].data(),additions[k].size);
            start=r.start;break;
        }
    }
    out.append(src.data()+start,src.size-start);
    return seen==15&&out.ok&&r.ok;
}
}
