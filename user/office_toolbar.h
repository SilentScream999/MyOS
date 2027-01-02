#pragma once
#include "native_controls.h"

namespace paper {
constexpr uint32_t white=0xffffffff,ink=0xff252232,muted=0xff595469,line=0xffdcd9e5,
    wash=0xffefecf9,violet=0xff5e4cb7,teal=0xff197d6c,selection=0xffdbd4ff;
constexpr uint32_t base=0xff211e2e,panel=0xff302c41,edge=0xff514b64,
    text=0xfff5f3fc,quiet=0xffc7c1d7,lilac=0xffc6b5ff,mint=0xff8be1cb;
constexpr int menu_x=9,menu_w=43,height=32;
static bool compact=false;
static int tools_y(){return compact?7:43;}
static int font_x(){return menu_x+4*menu_w+9;}
static int face_width(int w){return w>=850||w<690?151:117;}
static int actions_y(int w){return tools_y()+(w<690?36:0);}
static int bottom(int w){return actions_y(w)+height+7;}
static int drop_y(){return tools_y()+height+9;}
static int menu_at(int x,int y){
    if(x<menu_x||x>=menu_x+4*menu_w||y<tools_y()||y>=tools_y()+height)return -1;
    return (x-menu_x)/menu_w;
}
static void header(NativeSurface& s,const char* path,bool dirty,bool ledger,int menu){
    int y=tools_y();
    s.rect(0,0,s.w,bottom(s.w),white);
    s.rounded(5,y-3,s.w-10,bottom(s.w)-y-1,13,ledger?0xffeaf4f2:0xfff0eef8);
    const char* labels[]={"File","Edit","View",ledger?"Sheet":"Help"};
    for(int i=0;i<4;++i){
        int x=menu_x+i*menu_w;
        if(menu==i)s.rounded(x,y,menu_w,height,7,ledger?0xffc4e8df:selection);
        s.centered_text(x,y,menu_w,height,labels[i],ink,14);
    }
    if(compact){
        if(dirty)s.rounded(s.w-16,y+2,6,6,3,0xffbb6519);
        return;
    }
    const char* name=path[0]?path:ledger?"Workbook.xlsx":"Untitled.docx";
    for(const char* p=name;*p;++p)if(*p=='/')name=p+1;
    s.office_icon(ledger,9,3,32);
    s.text(47,9,name,ink,s.w-192,16);
    s.rounded(s.w-186,5,82,29,7,ledger?0xffd9f2ea:wash);
    s.centered_text(s.w-186,5,82,29,"Format",ledger?teal:violet,14);
    if(dirty||path[0]){
        if(dirty)s.rounded(s.w-79,16,7,7,3,0xffbb6519);
        else native_draw_icon(s,NativeIcon::Check,s.w-86,10,18,ledger?teal:violet);
        s.text(s.w-63,11,dirty?"Unsaved":"Saved",dirty?0xff934907:muted,s.w-4,12);
    }
}
static void popup(NativeSurface& s,int x,int y,int w,int h){
    s.rounded(x+2,y+3,w,h,6,0xffc7c3d0);
    s.rounded(x,y,w,h,6,line);
    s.rounded(x+1,y+1,w-2,h-2,5,white);
}
}
struct OfficeCommand {
    NativeIcon icon;
    const char *label,*hint;
    unsigned key;
    bool group=false;
};
struct OfficeBar {
    const OfficeCommand* actions;
    int count;
    bool ledger=false;
    int hover=-1,focus=-1;
    // The font selectors precede the visible commands. Compact and Format
    // follow them. Resolve visibility on each move after a resize.
    void advance(int width,int step){
        int n=count+4;
        do{focus=(focus+n+step)%n;}
        while((focus>=2&&focus<count+2&&!visible(focus-2,width))||
              (focus==count+3&&paper::compact));
    }
    static constexpr int toggle=100;
    // File and Edit still expose these shortcuts at narrow widths.
    bool visible(int i,int width)const{
        unsigned k=actions[i].key;
        return width<690||width>=(ledger?745:845)||(k!='n'&&k!='o'&&k!='S'&&k!='f');
    }
    int caption(const OfficeCommand& a)const{
        return a.key=='s'||a.key=='p'||a.icon==NativeIcon::Sum?
            ui_text_width(ui_font_for_pixels(12),a.label)+5:0;
    }
    int layout(NativeSurface& s,int width,bool paint,int mx=-1,int my=-1,unsigned active=0)const{
        int y=paper::tools_y(),cy=y+paper::height/2;
        int x=paper::menu_x+4*paper::menu_w+5,end=width-42;
        if(!paint&&mx>=end&&mx<width-8&&my>=y&&my<y+paper::height)return toggle;
        if(paint){
            s.rect(x-5,y+5,1,22,0xffc9cbd6);
            if(focus==count+2)native_focus_ring(s,end,y,34,32);
            if(hover==toggle)s.rounded(end,y,34,32,7,paper::line);
            for(int j=0;j<7;++j){
                int row=cy+(paper::compact?3-j:j-3);
                s.rect(end+16-j,row,2,2,paper::muted);
                s.rect(end+16+j,row,2,2,paper::muted);
            }
        }
        y=paper::actions_y(width);cy=y+paper::height/2;
        if(!paint&&(my<y||my>=y+paper::height))return -1;
        if(width<690){x=8;end=width-8;}
        else x=paper::font_x()+paper::face_width(width)+64;
        int n=0,extra=0,gaps=0;
        for(int i=0;i<count;++i)if(visible(i,width)){
            ++n;
            extra+=caption(actions[i]);
            if(actions[i].group)++gaps;
        }
        int gap=width<845?5:9;
        int room=end-x-gap*gaps;
        bool labels=room>=n*31+extra;
        if(labels)room-=extra;
        if(room>n*42)room=n*42;
        int j=0;
        for(int i=0;i<count;++i){
            if(!visible(i,width))continue;
            const auto& a=actions[i];
            if(a.group){
                if(paint)s.rect(x+gap/2,y+6,1,20,0xffc9cbd6);
                x+=gap;
            }
            int label=labels?caption(a):0;
            int w=label+(j+1)*room/n-j*room/n;
            ++j;
            if(!paint){
                if(mx>=x&&mx<x+w)return i;
            }else{
                bool on=(active&(1u<<i))!=0;
                if(on||hover==i)s.rounded(x,y,w-1,32,7,on?(ledger?0xffb9e5da:paper::selection):0xffdfe2ec);
                uint32_t color=on?(ledger?paper::teal:paper::violet):paper::ink;
                int center=x+(w-label)/2,size=w<26?19:23;
                if(a.icon==NativeIcon::Heading)
                    s.centered_text(x,y,w,32,a.key==0?"H1":"H2",color,w<26?12:14);
                else native_draw_icon(s,a.icon,center-size/2,cy-size/2-(a.icon==NativeIcon::Open?2:0),size,color);
                if(focus==i+2)native_focus_ring(s,x,y,w-1,32);
                if(label)s.centered_text(center+12,y,label,32,a.label,color,12);
            }
            x+=w;
        }
        return -1;
    }
    int hit(NativeSurface& s,int width,int x,int y)const{
        return y<paper::tools_y()||y>=paper::bottom(width)?-1:layout(s,width,false,x,y);
    }
    const char* hint(const char* fallback)const{
        if(focus>=2&&focus<count+2)return actions[focus-2].hint;
        if(hover==toggle)return paper::compact?"Show filename":"Compact toolbar";
        return hover>=0?actions[hover].hint:fallback;
    }
};
