#ifndef WYZAR_NATIVE_DIALOG_H
#define WYZAR_NATIVE_DIALOG_H
#include "native_ui.h"
#include "src/gui/window_input.h"

// Shared information/progress dialog geometry. Renderers and hit tests use the
// same content-dependent frame, including after a parent-window resize.
namespace NativeDialogStyle {
static constexpr uint32_t fill=0xff2d2739,edge=0xff494151,shadow=0xff100e18,
    ink=0xffeeebf8,muted=0xffb9aecb,accent=0xffc9b5ff,button=0xff403451,track=0xff15131e;
static constexpr int padding=20,line=22,body_top=54,chrome=124;
}
struct NativeDialogRect {
    int x,y,w,h;
    bool contains(int px,int py)const{return px>=x&&px<x+w&&py>=y&&py<y+h;}
};
struct NativeDialogLayout {
    int x,y,w,h,visible,total,extra;
    static int width(int canvas_width){return canvas_width-32<500?canvas_width-32:500;}
    static NativeDialogLayout fit(int canvas_width,int canvas_height,int lines,int extra=0){
        int w=width(canvas_width),capacity=(canvas_height-32-NativeDialogStyle::chrome-extra)/NativeDialogStyle::line;
        if(capacity<1)capacity=1;if(lines<1)lines=1;int visible=lines<capacity?lines:capacity;
        int h=NativeDialogStyle::chrome+visible*NativeDialogStyle::line+extra;
        return {(canvas_width-w)/2,(canvas_height-h)/2,w,h,visible,lines,extra};
    }
    int content_x()const{return x+NativeDialogStyle::padding;}
    int content_y()const{return y+NativeDialogStyle::body_top;}
    int content_width()const{return w-NativeDialogStyle::padding*2;}
    int max_scroll()const{return total-visible;}
    NativeDialogRect button(int width=90,int offset=0)const{return {x+w-NativeDialogStyle::padding-offset-width,y+h-46,width,30};}
    void draw(NativeSurface& s,const char* title)const{
        using namespace NativeDialogStyle;
        s.rounded(x+4,y+4,w,h,7,shadow);s.rounded(x,y,w,h,7,edge);s.rounded(x+1,y+1,w-2,h-2,6,fill);
        s.text(x+padding,y+16,title,ink,x+w-padding,18);
        s.rect(x+padding,y+h-58,w-padding*2,1,edge);
    }
};
static void native_dialog_button(NativeSurface& s,NativeDialogRect r,const char* label,bool enabled=true){
    using namespace NativeDialogStyle;
    s.rounded(r.x,r.y,r.w,r.h,4,edge);s.rounded(r.x+1,r.y+1,r.w-2,r.h-2,3,enabled?button:fill);
    s.centered_text(r.x,r.y,r.w,r.h,label,enabled?ink:0xff82788f,12);
}
static void native_dialog_progress(NativeSurface& s,int x,int y,int width,unsigned filled){
    s.rounded(x,y,width,8,3,NativeDialogStyle::track);
    if(filled>(unsigned)width)filled=width;
    if(filled)s.rounded(x,y,(int)filled,8,3,NativeDialogStyle::accent);
}
// Measure and paint with exactly the same glyph advances. A long path wraps
// without losing bytes; only complete lines inside the viewport are painted.
static int native_dialog_wrap(const char* value,int width,NativeSurface* surface=nullptr,int x=0,int y=0,int skip=0,int visible=0,uint32_t ink=NativeDialogStyle::ink){
    const UiFont* font=ui_font_for_pixels(12);char line[256];int used=0,pixels=0,row=0;
    if(width<1)width=1;
    for(const unsigned char* p=(const unsigned char*)value;;++p){unsigned c=*p;if(c=='\r')continue;if(c=='\t')c=' ';
        int advance=c?ui_font_glyph(font,c<32||c>126?'?':c)->advance:0;
        if(!c||c=='\n'||(used&&(pixels+advance>width||used==255))){
            line[used]=0;
            if(surface&&row>=skip&&row<skip+visible)surface->text(x,y+(row-skip)*NativeDialogStyle::line,line,ink,x+width,12);
            ++row;used=pixels=0;if(!c)return row;if(c=='\n')continue;
        }
        line[used++]=c<32||c>126?'?':c;pixels+=advance;
    }
}
struct NativeDialogRows {
    struct Row {char label[48],value[512];uint32_t color;};
    Row items[24]{};unsigned count=0;
    void clear(){count=0;}
    void add(const char* label,const char* value,uint32_t color=NativeDialogStyle::ink){
        if(count==24)return;auto& row=items[count++];native_copy(row.label,sizeof(row.label),label);native_copy(row.value,sizeof(row.value),value);row.color=color;
    }
    static int label_width(int width){return width/3<152?width/3:152;}
    int lines(int width)const{
        int total=0;for(unsigned i=0;i<count;++i)total+=native_dialog_wrap(items[i].value,width-(items[i].label[0]?label_width(width):0));return total;
    }
    void draw(NativeSurface& surface,const NativeDialogLayout& frame,int& scroll)const{
        if(scroll<0)scroll=0;if(scroll>frame.max_scroll())scroll=frame.max_scroll();
        int row=0,width=frame.content_width();
        for(unsigned i=0;i<count;++i){const auto& item=items[i];int indent=item.label[0]?label_width(width):0;
            int n=native_dialog_wrap(item.value,width-indent);
            if(row>=scroll&&row<scroll+frame.visible&&indent)surface.text(frame.content_x(),frame.content_y()+(row-scroll)*NativeDialogStyle::line,item.label,NativeDialogStyle::muted,frame.content_x()+indent-8,12);
            int first=scroll>row?scroll-row:0,end=scroll+frame.visible-row;if(end>n)end=n;
            if(first<end)native_dialog_wrap(item.value,width-indent,&surface,frame.content_x()+indent,frame.content_y()+(row+first-scroll)*NativeDialogStyle::line,first,end-first,item.color);
            row+=n;
        }
        if(frame.max_scroll()>0){
            int height=frame.visible*NativeDialogStyle::line,thumb=height*frame.visible/frame.total;if(thumb<12)thumb=12;
            surface.rect(frame.x+frame.w-11,frame.content_y(),3,height,NativeDialogStyle::track);
            surface.rect(frame.x+frame.w-11,frame.content_y()+(height-thumb)*scroll/frame.max_scroll(),3,thumb,NativeDialogStyle::accent);
        }
    }
};
static bool native_dialog_scroll(const NativeEvent& event,const NativeDialogLayout& frame,int& scroll){
    int before=scroll;
    if(event.type==4)scroll-=event.delta*3;
    else if(event.type==5){
        if(event.key==0x1041)--scroll;else if(event.key==0x1042)++scroll;
        else if(event.key==WIN_KEY_PAGE_UP)scroll-=frame.visible;else if(event.key==WIN_KEY_PAGE_DOWN)scroll+=frame.visible;
        else if(event.key==0x1100)scroll=0;else if(event.key==0x1101)scroll=frame.max_scroll();
    }
    if(scroll<0)scroll=0;if(scroll>frame.max_scroll())scroll=frame.max_scroll();return before!=scroll;
}
#endif
