#pragma once
#include "office_toolbar.h"

namespace fmt {
enum Field { Size, Foreground, Background, Align, Weight, Slant, Under, Strike, Border, Number, Family };
struct Style {
    uint32_t ink,fill;
    uint16_t size,number; // half points and OOXML number format ID
    uint8_t align,flags,border,family;
    char unavailable[48];
    bool operator==(const Style&)const=default;
    unsigned value(int field)const{
        switch(field){
        case Family:return family;
        case Size:return size;
        case Foreground:return ink;
        case Background:return fill;
        case Align:return align;
        case Border:return border;
        case Number:return number;
        default:return (flags>>(field-Weight))&1;
        }
    }
    void set(int field,unsigned v){
        switch(field){
        case Family:family=v;memset(unavailable,0,sizeof(unavailable));break;
        case Size:size=v;break;
        case Foreground:ink=v;break;
        case Background:fill=v;break;
        case Align:align=v;break;
        case Border:border=v;break;
        case Number:number=v;break;
        default:flags=(flags&~(1<<(field-Weight)))|(v<<(field-Weight));
        }
    }
};
static bool open=false;
struct Choice {int field=-1;unsigned value=0;};
static Choice panel(NativeSurface& s,bool ledger,Style style,int mx=-1,int my=-1){
    int x=s.w-359,y=paper::bottom(s.w)+1;
    if(ledger&&y+252>s.h)y=s.h-252;
    bool draw=mx<0;
    Choice choice;
    if(draw){
        paper::popup(s,x,y,350,ledger?248:193);
        s.text(x+13,y+8,ledger?"Format cells":"Format text",paper::ink,x+220,14);
        s.centered_text(x+282,y+4,60,26,"Done",ledger?paper::teal:paper::violet,14);
    }
    auto row=[&](int top,const char* label,int field,const char* const* names,const unsigned* values,int n){
        if(draw)s.text(x+13,y+top+5,label,paper::muted,x+90,12);
        int w=248/n;
        for(int i=0;i<n;++i){
            int left=x+90+w*i,at=y+top;
            int key=field<0?Weight+i:field;
            unsigned v=values?values[i]:!style.value(key);
            bool on=values?style.value(key)==v:style.value(key);
            if(mx>=left&&mx<left+w&&my>=at&&my<at+26)choice={key,v};
            if(!draw)continue;
            s.rounded(left,at,w-2,26,5,on?(ledger?0xffbae6da:paper::selection):0xfff1f3f7);
            if(!names&&v){
                s.rounded(left+w/2-11,at+3,20,20,4,on?paper::ink:paper::line);
                s.rounded(left+w/2-10,at+4,18,18,3,v);
            }else s.centered_text(left,at,w-2,26,names?names[i]:"Auto",paper::ink,12);
        }
    };
    const char* effects[]={"Bold","Italic","Underline","Strike"};
    const char* labels[]={"Auto","9","10","11","12","14","16"};
    const unsigned points[]={0,18,20,22,24,28,32};
    const unsigned inks[]={0,0xff20242b,0xff6546c8,0xff1758ae,0xff08755b,0xffbf3434,0xffad5706,0xffffffff};
    const unsigned fills[]={0,0xffffed99,0xffded6ff,0xffcae3ff,0xffb9eedb,0xffffd4d4,0xff1758ae,0xff252232};
    const char* aligns[]={"Auto","Left","Center","Right"};
    const unsigned alignIds[]={0,1,2,3};
    row(34,"Style",-1,effects,nullptr,4);
    row(64,"Size (pt)",Size,labels,points,7);
    row(94,"Text",Foreground,nullptr,inks,8);
    row(124,ledger?"Fill":"Highlight",Background,nullptr,fills,8);
    row(154,"Align",Align,aligns,alignIds,4);
    if(ledger){
        const char* numbers[]={"Auto","0","0.00","%","0.00%"};
        const unsigned ids[]={0,1,2,9,10};
        row(184,"Number",Number,numbers,ids,5);
        const char* edges[]={"None","All edges"};
        const unsigned borders[]={0,1};
        row(214,"Borders",Border,edges,borders,2);
    }
    if(!draw&&(mx<x||mx>=x+350||my<y||my>=y+(ledger?248:193)|| (mx>=x+280&&my<y+32)))open=false;
    return choice;
}
static bool button(int width,int x,int y){
    return !paper::compact&&x>=width-186&&x<width-104&&y>=5&&y<34;
}
}

#include "office_fonts.h"
