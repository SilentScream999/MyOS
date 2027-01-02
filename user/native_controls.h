#ifndef WYZAR_NATIVE_CONTROLS_H
#define WYZAR_NATIVE_CONTROLS_H
#include "native_ui.h"
#include "src/gui/power_icons.h"

enum class NativeIcon {
    Up, Refresh, Open, Minus, Plus, NarrowColumns, WideColumns, Fit, ActualSize, Back, Forward,
    NewFolder, NewFile, Rename, Copy, Cut, Paste, Delete, Install, Pin, ShowHidden, Eject, DisclosureDown,
    Play, Pause, Stop, Music, Archive, Properties, SortDate, SortAscending, SortDescending, Favourite, Check, Network,
    Save, SaveAs, Undo, Redo, Bold, Italic, Underline, List, Quote, Heading, Sum, Find
};

// Use the Start menu's restart artwork for refresh. Other toolbar symbols use
// the same stroke width and integer supersampling, without font glyphs/assets.
static unsigned native_icon_coverage(NativeIcon icon,int x,int y,int size){
    if(icon==NativeIcon::Refresh)return power_icon_coverage(false,x,y,size);
    unsigned coverage=0;
    for(int sy=0;sy<4;++sy)for(int sx=0;sx<4;++sx){
        int px=(x*8+sx*2+1)*24/size-96,py=(y*8+sy*2+1)*24/size-96;
        auto stroke=[&](int a,int b,int c,int d){return power_icon_stroke(px,py,a,b,c,d);};
        auto ring=[&](int cx,int cy,int radius){
            int dx=px-cx,dy=py-cy,distance=dx*dx+dy*dy;
            return distance>=(radius-6)*(radius-6)&&distance<=(radius+6)*(radius+6);
        };
        bool ink=false;
        if(icon==NativeIcon::Save||icon==NativeIcon::SaveAs){
            ink=stroke(-56,-56,30,-56)||stroke(30,-56,56,-30)||stroke(56,-30,56,56)||
                stroke(56,56,-56,56)||stroke(-56,56,-56,-56)||stroke(-26,-56,-26,-16)||
                stroke(-26,-16,20,-16)||stroke(20,-16,20,-56)||stroke(-28,56,-28,14)||
                stroke(-28,14,28,14)||stroke(28,14,28,56);
            if(icon==NativeIcon::SaveAs&&px>16&&py>16)ink=stroke(28,50,76,50)||stroke(52,26,52,74);
        }else if(icon==NativeIcon::Undo||icon==NativeIcon::Redo){
            if(icon==NativeIcon::Redo)px=-px;
            ink=stroke(-64,-18,-26,-56)||stroke(-64,-18,-26,20)||stroke(-64,-18,20,-18)||
                stroke(20,-18,49,-4)||stroke(49,-4,60,18)||stroke(60,18,60,48);
        }else if(icon==NativeIcon::Bold)ink=stroke(-35,-54,-35,54)||stroke(-35,-54,14,-54)||
            stroke(14,-54,34,-42)||stroke(34,-42,34,-16)||stroke(34,-16,14,0)||stroke(-35,0,16,0)||
            stroke(16,0,42,14)||stroke(42,14,42,39)||stroke(42,39,16,54)||stroke(16,54,-35,54);
        else if(icon==NativeIcon::NarrowColumns||icon==NativeIcon::WideColumns){
            int tip=icon==NativeIcon::WideColumns?40:10,tail=50-tip;
            ink=stroke(-66,-55,-66,55)||stroke(66,-55,66,55)||
                stroke(-tail,-30,-tip,0)||stroke(-tail,30,-tip,0)||
                stroke(tail,-30,tip,0)||stroke(tail,30,tip,0);
        }else if(icon==NativeIcon::Italic)ink=stroke(-8,-54,48,-54)||stroke(20,-54,-20,54)||stroke(-48,54,8,54);
        else if(icon==NativeIcon::Underline)ink=stroke(-42,-60,-42,8)||stroke(-42,8,-24,28)||
            stroke(-24,28,24,28)||stroke(24,28,42,8)||stroke(42,8,42,-60)||stroke(-55,60,55,60);
        else if(icon==NativeIcon::List)ink=stroke(-20,-44,62,-44)||stroke(-20,0,62,0)||stroke(-20,44,62,44)||
            stroke(-60,-44,-52,-44)||stroke(-60,0,-52,0)||stroke(-60,44,-52,44);
        else if(icon==NativeIcon::Quote)ink=ring(-34,-16,19)||ring(34,-16,19)||stroke(-15,-16,-15,12)||
            stroke(-15,12,-38,38)||stroke(53,-16,53,12)||stroke(53,12,30,38);
        else if(icon==NativeIcon::Heading)ink=stroke(-42,-55,-42,55)||stroke(42,-55,42,55)||stroke(-42,0,42,0);
        else if(icon==NativeIcon::Sum)ink=stroke(-48,-54,48,-54)||stroke(-48,-54,4,0)||
            stroke(4,0,-48,54)||stroke(-48,54,48,54);
        else if(icon==NativeIcon::Find)ink=ring(-14,-14,43)||stroke(16,16,60,60);
        else if(icon==NativeIcon::Play)ink=px>=-40&&px<=56&&py>=-64&&py<=64&&
            (py<0?-py:py)*96<=(56-px)*64;
        else if(icon==NativeIcon::Pause)ink=py>=-56&&py<=56&&((px>=-48&&px<=-16)||(px>=16&&px<=48));
        else if(icon==NativeIcon::Stop)ink=px>=-48&&px<=48&&py>=-48&&py<=48;
        else if(icon==NativeIcon::Music)ink=stroke(-24,40,-24,-48)||stroke(-24,-48,56,-64)||
            stroke(56,-64,56,24)||ring(-44,44,20)||ring(36,28,20);
        else if(icon==NativeIcon::Network)ink=stroke(-28,-64,28,-64)||stroke(28,-64,28,-24)||stroke(28,-24,-28,-24)||stroke(-28,-24,-28,-64)||
            stroke(0,-24,0,8)||stroke(-56,8,56,8)||stroke(-56,8,-56,32)||stroke(56,8,56,32)||
            stroke(-76,32,-36,32)||stroke(-36,32,-36,64)||stroke(-36,64,-76,64)||stroke(-76,64,-76,32)||
            stroke(36,32,76,32)||stroke(76,32,76,64)||stroke(76,64,36,64)||stroke(36,64,36,32);
        else if(icon==NativeIcon::Archive)ink=stroke(-56,-48,56,-48)||stroke(56,-48,56,56)||
            stroke(56,56,-56,56)||stroke(-56,56,-56,-48)||stroke(-56,-16,56,-16)||
            stroke(0,-48,0,56)||(py>-12&&py<52&&((py+12)/16)%2==0&&px>=-16&&px<=16);
        else if(icon==NativeIcon::Up)ink=stroke(0,56,0,-48)||stroke(-40,-8,0,-48)||stroke(0,-48,40,-8);
        else if(icon==NativeIcon::Back)ink=stroke(32,-48,-16,0)||stroke(-16,0,32,48);
        else if(icon==NativeIcon::Forward)ink=stroke(-32,-48,16,0)||stroke(16,0,-32,48);
        else if(icon==NativeIcon::Open)ink=stroke(-64,-32,-24,-32)||stroke(-24,-32,-8,-16)||
            stroke(-8,-16,64,-16)||stroke(64,-16,48,56)||stroke(48,56,-64,56)||
            stroke(-64,56,-64,-32)||stroke(-64,8,56,8);
        else if(icon==NativeIcon::Minus||icon==NativeIcon::Plus)
            ink=stroke(-48,0,48,0)||(icon==NativeIcon::Plus&&stroke(0,-48,0,48));
        else if(icon==NativeIcon::Fit)ink=
            stroke(-56,-16,-56,-48)||stroke(-56,-48,-24,-48)||
            stroke(24,-48,56,-48)||stroke(56,-48,56,-16)||
            stroke(-56,16,-56,48)||stroke(-56,48,-24,48)||
            stroke(24,48,56,48)||stroke(56,48,56,16)||
            stroke(-24,-16,24,-16)||stroke(24,-16,24,16)||
            stroke(24,16,-24,16)||stroke(-24,16,-24,-16);
        else if(icon==NativeIcon::ActualSize)ink=stroke(-52,-52,52,-52)||stroke(52,-52,52,52)||
            stroke(52,52,-52,52)||stroke(-52,52,-52,-52)||(px>=-12&&px<=12&&py>=-12&&py<=12);
        else if(icon==NativeIcon::NewFolder)ink=
            stroke(-64,-24,-64,-56)||stroke(-64,-56,-20,-56)||stroke(-20,-56,8,-24)||
            stroke(8,-24,64,-24)||stroke(64,-24,64,56)||stroke(64,56,-64,56)||
            stroke(-64,56,-64,-24)||stroke(-64,-8,64,-8)||stroke(-18,24,18,24)||stroke(0,6,0,42);
        else if(icon==NativeIcon::NewFile)ink=
            stroke(-48,-64,16,-64)||stroke(16,-64,48,-32)||stroke(48,-32,48,64)||
            stroke(48,64,-48,64)||stroke(-48,64,-48,-64)||stroke(16,-64,16,-32)||
            stroke(16,-32,48,-32)||stroke(-20,16,20,16)||stroke(0,-4,0,36);
        else if(icon==NativeIcon::Properties)ink=ring(0,0,64)||
            (px*px+(py+32)*(py+32)<=7*7)||stroke(0,-8,0,36)||stroke(-12,36,12,36);
        else if(icon==NativeIcon::SortDate)ink=
            stroke(-64,-44,24,-44)||stroke(24,-44,24,56)||stroke(24,56,-64,56)||stroke(-64,56,-64,-44)||
            stroke(-44,-64,-44,-28)||stroke(4,-64,4,-28)||stroke(-64,-12,24,-12)||
            stroke(-44,12,-28,12)||stroke(-44,36,-28,36)||stroke(-4,12,8,12)||
            stroke(64,-44,64,56)||stroke(44,36,64,56)||stroke(64,56,84,36);
        else if(icon==NativeIcon::SortAscending)ink=stroke(-40,20,0,-20)||stroke(0,-20,40,20);
        else if(icon==NativeIcon::SortDescending)ink=stroke(-40,-20,0,20)||stroke(0,20,40,-20);
        else if(icon==NativeIcon::Check)ink=stroke(-48,0,-16,32)||stroke(-16,32,56,-40);
        else if(icon==NativeIcon::Favourite)ink=stroke(0,-68,20,-20)||stroke(20,-20,72,-16)||stroke(72,-16,32,16)||
            stroke(32,16,44,68)||stroke(44,68,0,40)||stroke(0,40,-44,68)||stroke(-44,68,-32,16)||
            stroke(-32,16,-72,-16)||stroke(-72,-16,-20,-20)||stroke(-20,-20,0,-68);
        else if(icon==NativeIcon::Rename)ink=
            stroke(-56,56,-48,28)||stroke(-48,28,36,-56)||stroke(36,-56,56,-36)||
            stroke(56,-36,-28,48)||stroke(-28,48,-56,56)||
            stroke(-48,28,-28,48)||stroke(20,-40,40,-20);
        else if(icon==NativeIcon::Copy)ink=
            stroke(-64,24,-64,-64)||stroke(-64,-64,24,-64)||stroke(24,-64,24,-40)||
            stroke(-64,24,-40,24)||stroke(-32,-32,64,-32)||stroke(64,-32,64,64)||
            stroke(64,64,-32,64)||stroke(-32,64,-32,-32);
        else if(icon==NativeIcon::Cut)ink=ring(-40,40,24)||ring(40,40,24)||
            stroke(-24,20,52,-64)||stroke(24,20,-52,-64);
        else if(icon==NativeIcon::Paste)ink=
            stroke(-52,-48,-24,-48)||stroke(24,-48,52,-48)||stroke(52,-48,52,64)||
            stroke(52,64,-52,64)||stroke(-52,64,-52,-48)||stroke(-24,-64,24,-64)||
            stroke(24,-64,24,-28)||stroke(24,-28,-24,-28)||stroke(-24,-28,-24,-64)||
            stroke(-24,4,24,4)||stroke(-24,32,24,32);
        else if(icon==NativeIcon::Delete)ink=
            stroke(-64,-40,64,-40)||stroke(-24,-40,-24,-64)||stroke(-24,-64,24,-64)||
            stroke(24,-64,24,-40)||stroke(-48,-16,-40,64)||stroke(-40,64,40,64)||
            stroke(40,64,48,-16)||stroke(-16,0,-16,40)||stroke(16,0,16,40);
        else if(icon==NativeIcon::Install)ink=
            stroke(0,-64,0,24)||stroke(-32,-8,0,24)||stroke(0,24,32,-8)||
            stroke(-64,24,-64,64)||stroke(-64,64,64,64)||stroke(64,64,64,24);
        else if(icon==NativeIcon::Pin)ink=
            stroke(-36,-64,36,-64)||stroke(-24,-64,-24,-12)||stroke(-24,-12,-52,16)||
            stroke(-52,16,52,16)||stroke(52,16,24,-12)||stroke(24,-12,24,-64)||stroke(0,16,0,72);
        else if(icon==NativeIcon::ShowHidden)ink=
            stroke(-72,0,-48,-28)||stroke(-48,-28,0,-44)||stroke(0,-44,48,-28)||stroke(48,-28,72,0)||
            stroke(72,0,48,28)||stroke(48,28,0,44)||stroke(0,44,-48,28)||stroke(-48,28,-72,0)||
            px*px+py*py<=18*18;
        else if(icon==NativeIcon::Eject){
            int distance=px<0?-px:px;
            ink=(py>=-56&&py<=20&&distance*76<=(py+56)*56)||
                (px>=-56&&px<=56&&py>=44&&py<=60);
        }
        else if(icon==NativeIcon::DisclosureDown)ink=stroke(-48,-24,0,24)||stroke(0,24,48,-24);
        if(ink)++coverage;
    }
    return coverage;
}
static void native_draw_icon(NativeSurface& surface,NativeIcon icon,int x,int y,int size,uint32_t color){
    for(int py=0;py<size;++py)for(int px=0;px<size;++px){
        if(x+px<0||x+px>=surface.w||y+py<0||y+py>=surface.h)continue;
        unsigned coverage=native_icon_coverage(icon,px,py,size);
        if(coverage){auto& pixel=surface.pixels[(y+py)*surface.w+x+px];
            pixel=ui_font_blend(pixel,color,(uint8_t)((coverage*255+8)/16));}
    }
}
struct NativeToolbarButton {
    int x,y,w,h;NativeIcon icon;const char* label;const char* hint;
    bool hit(int px,int py)const{return px>=x&&px<x+w&&py>=y&&py<y+h;}
    void draw(NativeSurface& surface,bool enabled=true,bool hover=false,bool active=false)const{
        hover=hover&&enabled;active=active&&enabled;
        uint32_t edge=active?0xff9971cb:hover?0xff87729f:0xff41394f;
        uint32_t fill=active?0xff44315f:hover?0xff3b304e:0xff2c273b;
        uint32_t ink=!enabled?0xff756d85:active?0xffe3c9ff:0xffeeebf8;
        surface.rounded(x,y,w,h,6,edge);surface.rounded(x+1,y+1,w-2,h-2,5,fill);
        int text_width=label?ui_text_width(ui_font_for_pixels(12),label):0;
        int size=18,start=x+(w-size-(text_width?text_width+5:0))/2;
        // Folder artwork sits below the center of its logical square. Align
        // its visible silhouette with the label, rather than the empty margin.
        int icon_y=y+(h-size)/2-(icon==NativeIcon::Open?2:0);
        native_draw_icon(surface,icon,start,icon_y,size,ink);
        if(text_width)surface.text(start+size+5,y+(h-ui_font_for_pixels(12)->height)/2,label,ink,x+w-4,12);
    }
};

// Toolbar focus is opt-in. Until Tab enters the strip, apps retain their
// arrows, playback controls and editing shortcuts. Escape exits the strip.
struct NativeToolbarFocus {
    int index=-1;
    template<class Enabled,class Activate>
    bool event(const NativeEvent& e,int count,Enabled enabled,Activate activate,bool& dirty){
        if(e.type==1&&index>=0){index=-1;dirty=true;}
        if(e.type!=5||(e.mods&5))return false;
        if(e.key==9||(index>=0&&e.key>=0x1041&&e.key<=0x1044)){
            bool back=e.key==9?(e.mods&2):e.key==0x1041||e.key==0x1044;
            if(index<0&&back)index=0;
            for(int n=0;n<count;++n){
                index=(index+count+(back?-1:1))%count;
                if(enabled(index)){dirty=true;return true;}
            }
            index=-1;dirty=true;return true;
        }
        if(index<0)return false;
        if(e.key==27){index=-1;dirty=true;return true;}
        if(e.key==10||e.key==13||e.key==' '){
            if(enabled(index))activate(index);
            dirty=true;return true;
        }
        return false;
    }
    void draw(NativeSurface& s,NativeToolbarButton b)const{
        native_focus_ring(s,b.x-2,b.y-2,b.w+4,b.h+4);
    }
};
#endif
