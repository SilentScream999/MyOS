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
static int panel_focus=0;
struct Choice {int field=-1;unsigned value=0;};
static Choice panel(NativeSurface& s,bool ledger,Style style,int mx=-1,int my=-1,int requested=-1){
    int ordinal=0;
    int x=s.w-359,y=paper::bottom(s.w)+1;
    if(ledger&&y+252>s.h)y=s.h-252;
    bool draw=mx<0&&requested<0;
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
            int item=ordinal++;
            if(item==requested)choice={key,v};
            if(!draw)continue;
            s.rounded(left,at,w-2,26,5,on?(ledger?0xffbae6da:paper::selection):0xfff1f3f7);
            if(!names&&v){
                s.rounded(left+w/2-11,at+3,20,20,4,on?paper::ink:paper::line);
                s.rounded(left+w/2-10,at+4,18,18,3,v);
            }else s.centered_text(left,at,w-2,26,names?names[i]:"Auto",paper::ink,12);
            if(item==panel_focus)native_focus_ring(s,left,at,w-2,26);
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
    if(draw&&panel_focus==ordinal)native_focus_ring(s,x+282,y+4,60,26);
    if(requested==ordinal)open=false;
    if(requested<0&&!draw&&(mx<x||mx>=x+350||my<y||my>=y+(ledger?248:193)|| (mx>=x+280&&my<y+32)))open=false;
    return choice;
}
static bool button(int width,int x,int y){
    return !paper::compact&&x>=width-186&&x<width-104&&y>=5&&y<34;
}
}

#include "office_fonts.h"

namespace fmt {
static void focus_ring(NativeSurface& s,const OfficeBar& bar){
    if(bar.focus==0||bar.focus==1){
        int field=bar.focus?Size:Family;
        native_focus_ring(s,picker.left(s.w,field),paper::tools_y(),picker.width(s.w,field),32);
    }else if(bar.focus==bar.count+3&&!paper::compact)
        native_focus_ring(s,s.w-186,5,82,29);
}
// Only F6 enters the ribbon. Return false in the document so its existing
// text input, spreadsheet movement and accelerators keep their semantics.
template<class Apply,class Command>
static bool keyboard(NativeSurface& s,OfficeBar& bar,const NativeEvent& e,Style st,Apply apply,Command command){
    if(e.type==1||e.type==8){bar.focus=-1;panel_focus=0;}
    if(e.type!=5||picker.field>=0)return false;
    int k=e.key;
    if(k==0x203f){
        if(open||bar.focus>=0){open=false;bar.focus=-1;}
        else{bar.focus=0;if(e.mods&2)bar.advance(s.w,-1);}
        return true;
    }
    if(!open&&bar.focus<0)return false;
    if(k==27||(e.mods&5)){
        open=false;bar.focus=-1;panel_focus=0;return k==27;
    }
    bool move=k==9||(k>=0x1041&&k<=0x1044);
    bool activate=k==10||k==13||k==' ';
    int step=(k==9?(e.mods&2):k==0x1041||k==0x1044)?-1:1;
    if(open){
        // Style, size, two palettes, alignment, optional number and border, Done.
        int count=4+7+8+8+4+(bar.ledger?7:0)+1;
        if(move)panel_focus=(panel_focus+count+step)%count;
        if(activate){
            auto c=panel(s,bar.ledger,st,-1,-1,panel_focus);
            if(c.field>=0)apply(c);
            if(!open)panel_focus=0;
        }
        return true;
    }
    if(move)bar.advance(s.w,step);
    if(activate){
        int target=bar.focus;bar.focus=-1;
        if(target<2){
            picker.field=target?Size:Family;
            picker.hot=picker.index(st,bar.ledger);if(picker.hot<0)picker.hot=0;
        }else if(target==bar.count+3){open=true;panel_focus=0;}
        else if(target==bar.count+2){paper::compact=!paper::compact;}
        else if(bar.visible(target-2,s.w))command(bar.actions[target-2].key);
    }
    return true;
}
}
