#pragma once
#include "office_font_data.h"

namespace fmt {
static constexpr const char* families[]={"Selawik","DejaVu Sans","DejaVu Serif","DejaVu Sans Mono"};
static constexpr int sizes[]={8,9,10,11,12,13,14,16,18};
static const char* family_name(unsigned id){return families[id>=1&&id<=4?id-1:0];}
static const UiFont* face(unsigned id,int px){
    using namespace office_atlas;
    auto fonts=id==2?sans_fonts:id==3?serif_fonts:id==4?mono_fonts:selawik_fonts;
    auto best=fonts;
    for(unsigned i=1;i<sizeof(selawik_fonts)/sizeof(*fonts);++i){
        if(2*px<best->pixels+fonts[i].pixels)break;
        best=fonts+i;
    }
    return best;
}
static int pixels(unsigned half){return (half*2+1)/3;}
static void point_text(unsigned half,char* text){
    native_number(half/2,text);
    if(half%2)native_copy(text+native_length(text),3,".5");
}

struct FontPicker {
    int field=-1,hot=-1;
    void close(){field=hot=-1;}
    int count()const{return field==Family?4:int(sizeof(sizes)/sizeof(*sizes));}
    int left(int w,int key)const{return paper::font_x()+(key==Size?paper::face_width(w)+5:0);}
    int width(int w,int key)const{return key==Family?paper::face_width(w):52;}
    int step(int h)const{
        int room=(h-paper::drop_y()-10)/count();
        return room>30?30:room;
    }
    int popup_width()const{return field==Family?206:78;}
    int index(Style st,bool ledger)const{
        if(field==Family)return st.unavailable[0]?-1:st.family?st.family-1:0;
        int half=st.size?st.size:ledger?22:24;
        for(int i=0;i<count();++i)if(sizes[i]*2==half)return i;
        return -1;
    }
    void draw(NativeSurface& s,Style st,bool ledger)const{
        int y=paper::tools_y();
        char pts[12];point_text(st.size?st.size:ledger?22:24,pts);
        for(int kindex=0;kindex<2;++kindex){
            int key=kindex?Size:Family;
            int x=left(s.w,key),w=width(s.w,key);
            s.rounded(x,y+1,w,30,6,field==key?(ledger?paper::teal:paper::violet):paper::line);
            s.rounded(x+1,y+2,w-2,28,5,paper::white);
            const char* label=key==Size?pts:st.unavailable[0]?st.unavailable:family_name(st.family);
            s.text(x+7,y+8,label,key==Family&&st.unavailable[0]?0xff934907:paper::ink,x+w-18,12);
            native_draw_icon(s,NativeIcon::DisclosureDown,x+w-18,y+9,14,paper::muted);
        }
        if(field<0)return;
        int x=left(s.w,field),w=popup_width(),row=step(s.h),top=paper::drop_y();
        bool fallback=field==Family&&st.unavailable[0];
        paper::popup(s,x,top-5,w,count()*row+10+(fallback?28:0));
        if(fallback)s.text(x+10,top+count()*row+6,"Showing Selawik instead",0xff934907,x+w-6,12);
        int chosen=index(st,ledger);
        for(int i=0;i<count();++i){
            int at=top+i*row;
            if(i==hot||i==chosen)s.rounded(x+4,at,w-8,row,5,i==hot?paper::wash:ledger?0xffd9f2ea:paper::selection);
            if(i==hot)native_focus_ring(s,x+4,at,w-8,row);
            if(i==chosen)native_draw_icon(s,NativeIcon::Check,x+7,at+(row-16)/2,16,ledger?paper::teal:paper::violet);
            if(field==Family){
                auto font=face(i+1,15);
                ui_text_draw(s.pixels,s.w,s.h,s.w,font,x+29,at+(row-font->height)/2,families[i],paper::ink,x,at,x+w-5,at+row);
            }else{
                char label[8];native_number(sizes[i],label);
                s.centered_text(x+20,at,w-30,row,label,paper::ink,14);
            }
        }
    }
    bool event(NativeSurface& s,const NativeEvent& e,Style st,bool ledger,Choice& choice){
        bool click=e.type==1&&e.key==1;
        int y=paper::tools_y();
        if(click&&e.y>=y&&e.y<y+32){
            for(int kindex=0;kindex<2;++kindex){
                int key=kindex?Size:Family;
                if(e.x>=left(s.w,key)&&e.x<left(s.w,key)+width(s.w,key)){
                    field=field==key?-1:key;hot=-1;open=false;return true;
                }
            }
        }
        if(field<0)return false;
        int item=-1,x=left(s.w,field),dy=e.y-paper::drop_y();
        if(dy>=0&&e.x>=x&&e.x<x+popup_width()&&dy<step(s.h)*count())item=dy/step(s.h);
        if(e.type==3){hot=item;return true;}
        if(e.type==5){
            int k=e.key;
            if(k==9||k==0x1041||k==0x1042){
                if(hot<0)hot=index(st,ledger);
                hot=(hot+count()+((k==0x1041||(k==9&&(e.mods&2)))?-1:1))%count();return true;
            }
            if(k=='\n'||k=='\r'||k==' ')item=hot;
            else {close();return k==27;}
        }else if(!click)return true;
        if(item>=0)choice={field,unsigned(field==Family?item+1:sizes[item]*2)};
        close();return true;
    }
};
static FontPicker picker;
}
