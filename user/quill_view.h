#pragma once
// Quill's visual layout uses byte offsets into the original document. Hidden
// delimiters have zero advance, so selections and history still refer to it.
namespace page {
enum Flags : unsigned char { Bold=1,Italic=2,Underline=4,Title=8,Heading=16,Quote=32,Hidden=64,Closing=128 };
static bool source=false;
static unsigned char style[CAP+1];
static unsigned words=0;
static int zoom=1;
static int side(){return surface.w>876?(surface.w-756)/2:surface.w/14;}
static int inset(){return surface.w<600?36:62;}
static int size(unsigned i){
    int base=style[i]&Title?21:style[i]&Heading?18:16;
    int half=rich::pool->runs[rich::ids[i]].style.size;
    if(!source&&half)base=fmt::pixels(half);
    return zoom==1?base:zoom==0?base-2:base==21?24:base+2;
}
static const UiFont* font_at(unsigned i){
    return fmt::face(source?0:rich::pool->runs[rich::ids[i]].style.family,size(i));
}
static int marker(char c){return c=='*'?Bold:c=='_'?Italic:c=='+'?Underline:0;}
static void parse(){
    memset(style,0,length+1);
    words=0;
    for(unsigned start=0;start<=length;){
        unsigned end=line_end(start),first=start,block=0;
        if(!source){
            if(end-start>=3&&text[start]=='#'&&text[start+1]=='#'&&text[start+2]==' '){block=Heading;first+=3;}
            else if(end-start>=2&&text[start+1]==' '){
                if(text[start]=='#'){block=Title;first+=2;}
                if(text[start]=='>'){block=Quote;first+=2;}
            }
            for(unsigned i=start;i<first;++i)style[i]=Hidden|block;
            unsigned opened[5]={};
            for(unsigned i=first;i+1<end;++i){
                int mask=marker(text[i]);
                if(!mask||text[i]!=text[i+1])continue;
                if(opened[mask]){
                    unsigned j=opened[mask]-1;
                    style[j]=style[j+1]=Hidden|mask;
                    style[i]=style[i+1]=Hidden|Closing|mask;
                    opened[mask]=0;
                }else opened[mask]=i+1;
                ++i;
            }
        }
        unsigned flags=block;bool in_word=false;
        for(unsigned i=first;i<=end;++i){
            if(style[i]&Hidden){
                flags^=style[i]&7;
                style[i]|=block;style[i+1]|=block;
                ++i;continue;
            }
            style[i]=flags;
            if(i<end&&text[i]>' '){if(!in_word)++words;in_word=true;}
            else in_word=false;
        }
        if(end==length)break;
        start=end+1;
    }
}
static unsigned skip_open(unsigned i){
    while(i<length&&(style[i]&Hidden)&&!(style[i]&Closing))++i;
    return i;
}
static unsigned skip_close(unsigned i){
    while(i>0&&(style[i-1]&Closing))--i;
    return i;
}
static void glyph(unsigned i,int x,int y,int advance,int right,bool reading=false){
    if((style[i]&Hidden)||text[i]=='\t'||text[i]=='\r')return;
    auto font=font_at(i);
    y+=(LINE_HEIGHT-font->height)/2;
    char str[]={text[i],0};
    uint32_t ink=style[i]&Quote?0xff536c92:0xff20242b;
    auto& run=rich::pool->runs[rich::ids[i]].style;
    if(!source&&run.ink)ink=run.ink;
    if(!source&&run.fill&&(reading||i<low()||i>=high()))surface.rect(x,y,advance,font->height,run.fill);
    if(!source&&(run.flags&8))surface.rect(x,y+font->ascent*2/3,advance,1,ink);
    if(!source&&text[i]=='-'&&(i==0||text[i-1]=='\n')&&i+1<length&&text[i+1]==' '){
        surface.rounded(x,y+font->height/2-2,5,5,2,ink);return;
    }
    for(int offset=0;offset<=(int)bool(style[i]&(Title|Heading|Bold));++offset){
        if(style[i]&Italic){
            for(int dy=0;dy<font->height;++dy)
                ui_text_draw(surface.pixels,surface.w,surface.h,surface.w,font,x+offset+(font->ascent-dy)/5,y,str,ink,
                    x-2,y+dy,right,y+dy+1);
        }else ui_text_draw(surface.pixels,surface.w,surface.h,surface.w,font,x+offset,y,str,ink,
                           x-2,y,right,y+font->height);
    }
    if(style[i]&Underline)surface.rect(x,y+font->ascent+1,advance,1,ink);
}
}
