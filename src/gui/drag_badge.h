#ifndef WYZAR_DRAG_BADGE_H
#define WYZAR_DRAG_BADGE_H
#include <stdint.h>
#include "ui_font.h"
// Immutable, pointer-free overlay snapshot. It survives source/window teardown
// and is repaired using the same old/new damage rules as cursor and outlines.
struct DragBadge {int x=0,y=0;unsigned count=0,mode=0;};
constexpr int DRAG_BADGE_WIDTH=136,DRAG_BADGE_HEIGHT=38;
static bool drag_badge_equal(const DragBadge& a,const DragBadge& b){return a.x==b.x&&a.y==b.y&&a.count==b.count&&a.mode==b.mode;}
static uint32_t drag_badge_pixel(const DragBadge& badge,int x,int y){
    x-=badge.x;y-=badge.y;if(!badge.count||x<0||x>=DRAG_BADGE_WIDTH||y<0||y>=DRAG_BADGE_HEIGHT)return 0;
    uint32_t accent=badge.mode?0xffd6bdff:0xffa79bb5;
    if(!x||!y||x==DRAG_BADGE_WIDTH-1||y==DRAG_BADGE_HEIGHT-1)return accent;
    if(x>=9&&x<=24&&y>=8&&y<=29){
        if(x==9||x==24||y==8||y==29)return accent;
        if(y==15||y==20||y==25)if(x>=13&&x<=20)return 0xffa79bb5;
    }
    if(badge.count>1&&x>=5&&x<=20&&y>=5&&y<=26&&(x==5||y==5))return accent;
    const char* mode=badge.mode==1?"Copy":badge.mode==2?"Move":"No drop";
    char amount[16];unsigned n=0,value=badge.count;char reversed[12];do{reversed[n++]=(char)('0'+value%10);value/=10;}while(value);
    unsigned length=n;for(unsigned i=0;i<n;++i)amount[i]=reversed[n-i-1];
    const char* suffix=badge.count==1?" item":" items";for(unsigned i=0;suffix[i];++i)amount[length++]=suffix[i];amount[length]=0;
    if(x>=34){
        const UiFont* font=ui_font_for_pixels(12);const char* line=y<19?mode:amount;int top=y<19?3:20,pen=34;
        for(const char* p=line;*p&&pen<DRAG_BADGE_WIDTH-6;++p){const UiGlyph* glyph=ui_font_glyph(font,(uint8_t)*p);
            int gx=x-pen-glyph->left,gy=y-top-font->ascent+glyph->top;
            if(gx>=0&&gx<glyph->width&&gy>=0&&gy<glyph->height){
                unsigned coverage=font->coverage[glyph->offset+gy*glyph->width+gx];
                return ui_font_blend(0xff30263e,0xfff1eafa,(uint8_t)coverage);
            }pen+=glyph->advance;
        }
    }
    return 0xff30263e;
}
#endif
