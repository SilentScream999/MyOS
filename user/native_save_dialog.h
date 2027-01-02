#ifndef WYZAR_NATIVE_SAVE_DIALOG_H
#define WYZAR_NATIVE_SAVE_DIALOG_H
#include "native_dialog.h"
#include "native_file_dialog.h"

// Opt-in file destination picker. The app owns the event loop and file write.
// A second extension enables the format switch in the existing system picker.
static bool native_save_as(NativeFileDialog& picker,const char* initial,
                           const char* primary=nullptr,const char* alternate=nullptr,
                           NativeSaveColors colors={}){
    // A format switch needs two valid, short extensions.
    if((primary==nullptr)!=(alternate==nullptr))return false;
    if(primary&&(*primary!='.'||*alternate!='.'||native_length(primary)>15||native_length(alternate)>15))return false;
    if(picker.window||!picker.show(true,initial))return false;
    picker.colors=colors;
    picker.primary=primary;
    picker.alternate=alternate;
    return true;
}

// In-window confirmation for a pending close, open or new document action.
// The caller must keep edits and its pending action until Save succeeds.
struct NativeSavePrompt {
    enum Choice { Wait, Cancel, Discard, Save };
    NativeDialogLayout layout;
    NativeSaveColors colors;
    bool replacing;
    explicit NativeSavePrompt(const NativeSurface& s,NativeSaveColors theme={},bool overwrite=false)
        :layout(NativeDialogLayout::fit(s.w,s.h,2)),colors(theme),replacing(overwrite){}
    NativeDialogRect button(Choice choice)const{
        int w=(layout.content_width()-16)/3;
        if(w>94)w=94;
        if(choice==Cancel)return {layout.content_x(),layout.y+layout.h-46,w,30};
        return layout.button(w,choice==Discard?w+8:0);
    }
    // Each client has one active prompt. Reset before handing off an action,
    // including when Save opens a second overwrite confirmation.
    static inline Choice selected=Save;
    static Choice finish(Choice value){selected=Save;return value;}
    static Choice navigate(uint32_t k,uint32_t mods,bool overwrite){
        if(k==27)return finish(Cancel);
        if(k=='\n'||k=='\r'||k==' ')return finish(selected);
        if(k==9||(k>=0x1041&&k<=0x1044)){
            bool back=k==9?(mods&2):k==0x1041||k==0x1044;
            do{selected=Choice(1+(selected-1+(back?2:1))%3);}while(overwrite&&selected==Discard);
        }
        return Wait;
    }
    static Choice key(uint32_t k){
        return k==27?Cancel:(k=='\n'||k=='\r')?Save:Wait;
    }
    Choice click(int x,int y)const{
        selected=Save;
        if(button(Save).contains(x,y))return Save;
        if(!replacing&&button(Discard).contains(x,y))return Discard;
        if(button(Cancel).contains(x,y))return Cancel;
        return Wait;
    }
    void draw(NativeSurface& s,const char* path,const char* warning=nullptr)const{
        const auto& l=layout;
        s.rect(l.x+3,l.y+4,l.w,l.h,0xff121624);
        s.rect(l.x,l.y,l.w,l.h,colors.panel);
        s.rect(l.x,l.y,l.w,1,colors.edge);
        int x=l.content_x(),y=l.content_y(),right=x+l.content_width();
        s.text(x,l.y+15,replacing?"Replace existing file?":"Save changes?",colors.ink,right,18);
        const char* name=path&&*path?path:"Untitled";
        for(const char* p=name;*p;++p)if(*p=='/')name=p+1;
        s.text(x,y,name,colors.ink,right,14);
        const char* detail=replacing?"The existing file will be overwritten.":"Discarding will lose your unsaved changes.";
        s.text(x,y+22,warning&&*warning?warning:detail,warning&&*warning?0xffffbcbc:colors.muted,right,12);
        s.rect(x,l.y+l.h-58,l.content_width(),1,colors.control);
        auto action=[&](Choice choice,const char* label){
            auto r=button(choice);
            s.rounded(r.x,r.y,r.w,r.h,7,choice==Save?colors.primary:colors.control);
            if(selected==choice)native_focus_ring(s,r.x-3,r.y-3,r.w+6,r.h+6);
            s.centered_text(r.x,r.y,r.w,r.h,label,choice==Save?colors.primary_ink:colors.ink,12);
        };
        action(Cancel,"Cancel");
        if(!replacing)action(Discard,"Discard");
        action(Save,replacing?"Replace":"Save");
    }
};
#endif
