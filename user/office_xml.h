#pragma once
#include "office_package.h"
namespace office {
static void read_family(fmt::Style& style,Span name){
    if(!name.n)return;
    for(unsigned i=1;i<=4;++i)if(name.is(fmt::family_name(i))){
        style.set(fmt::Family,i);return;
    }
    // Keep uninstalled names in the original XML, even if too long for the UI.
    unsigned used=0;
    if(!name.decode(style.unavailable,sizeof(style.unavailable),used))
        native_copy(style.unavailable,sizeof(style.unavailable),"Other font");
}
static uint32_t rgb(Span s){
    if(s.n!=6&&s.n!=8)return 0;
    uint32_t c=0;
    for(unsigned i=s.n-6;i<s.n;++i){
        char ch=s.p[i];
        int n=ch>='0'&&ch<='9'?ch-'0':(ch|32)-'a'+10;
        if(n<0||n>15)return 0;
        c=c*16+n;
    }
    return 0xff000000|c;
}
static void hex(Buffer& b,uint32_t color){
    for(int n=20;n>=0;n-=4)b.append(&"0123456789ABCDEF"[(color>>n)&15],1);
}
static int alignment(Span s){
    return s.is("left")||s.is("start")?1:s.is("center")?2:s.is("right")||s.is("end")?3:0;
}
static const char* direction(int n){return n==2?"center":n==3?"right":"left";}
static Span element(Reader& r){
    unsigned start=r.start,level=r.depth;
    if(!r.empty)while(r.next())if(r.closing&&r.depth<level)break;
    return {r.p+start,r.pos-start};
}
// Copy property elements the editor has not changed, including vendor extensions.
template<class Skip> static void retain_children(Buffer& b,Span raw,Skip skip){
    if(!raw.n)return;
    Reader r(raw);
    while(r.next())if(!r.closing&&r.name.n&&r.depth+unsigned(r.empty)==2){
        bool omit=skip(r.name);
        Span part=element(r);
        if(!omit)b.append(part.p,part.n);
    }
    if(!r.ok)b.ok=false;
}
}
