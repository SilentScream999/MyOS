#ifndef WYZAR_NATIVE_TOOLS_H
#define WYZAR_NATIVE_TOOLS_H
#include "native_text.h"
#include "native_audio.h"
static bool tool_equal(const char* a,const char* b){while(*a&&*a==*b){++a;++b;}return *a==*b;}
static bool tool_join(const char* base,const char* name,char* out){
    unsigned a=native_length(base),b=native_length(name),slash=a&&base[a-1]!='/'?1:0;
    if(!a||base[0]!='/'||a+b+slash>=256)return false;
    memcpy(out,base,a);if(slash)out[a++]='/';memcpy(out+a,name,b+1);return true;
}
static void tool_parent(const char* path,char* out){
    native_copy(out,256,path);unsigned n=native_length(out);while(n>1&&out[n-1]=='/')out[--n]=0;
    while(n>1&&out[n-1]!='/')out[--n]=0;if(n>1)out[n-1]=0;
}
static bool tool_extension(const char* path,const char* extension){
    unsigned n=native_length(path),m=native_length(extension);if(n<m)return false;
    for(unsigned i=0;i<m;++i){char c=path[n-m+i];if(c>='A'&&c<='Z')c+=32;if(c!=extension[i])return false;}return true;
}
static int64_t tool_open(const char* path,bool directory=false){
    const char* app=directory?"/bin/explorer.wiz":native_image_file(path)?"/bin/image_viewer.wiz":
        native_music_file(path)?"/bin/music_player.wiz":tool_extension(path,".mp4")?"/bin/video_player.wiz":(tool_extension(path,".md")||tool_extension(path,".docx"))?"/bin/quill.wiz":
        (tool_extension(path,".csv")||tool_extension(path,".xlsx"))?"/bin/ledger.wiz":tool_extension(path,".zip")?"/bin/archive_manager.wiz":"/bin/notepad.wiz";
    return (int64_t)native_call(216,(uint64_t)app,(uint64_t)path,0);
}
static bool tool_hit(int x,int y,int a,int b,int w,int h){return x>=a&&x<a+w&&y>=b&&y<b+h;}
static unsigned tool_progress(uint64_t done,uint64_t total,unsigned width){
    if(!total||!width)return 0;if(done>=total)return width;
    if(total>UINT64_MAX/width)return (unsigned)(done/(total/width+1));
    return (unsigned)(done*width/total);
}
static void tool_button(NativeSurface& s,int x,int y,int w,const char* label,bool enabled=true){
    s.rounded(x,y,w,30,4,enabled?0xff403451:0xff282432);
    s.centered_text(x,y,w,30,label,enabled?0xffeeebf8:0xff82788f,12);
}
static void tool_field(NativeSurface& s,NativeTextInput& input,const char* value,int y,bool focused,bool replace,int reserve=0){
    const uint32_t edge=focused?0xff9971cb:0xff494151,fill=0xff15131e;
    s.rect(16,y,s.w-32-reserve,30,edge);s.rect(17,y+1,s.w-34-reserve,28,fill);
    input.draw(s,24,y+7,s.w-24-reserve,value,focused&&replace,12,0xffeeebf8,fill);
}
// NativeTextInput owns insertion/selection; add bounded plain-text clipboard paste.
static bool tool_input_key(NativeTextInput& input,char* value,unsigned capacity,uint32_t key,uint32_t mods,bool& replace,unsigned frame){
    if((mods&1)&&(key=='v'||key=='V')){char paste[256];int64_t n=native_clipboard_get(paste,sizeof(paste));
        if(n<=0)return false;for(int64_t i=0;i<n;++i)if((unsigned char)paste[i]<32||(unsigned char)paste[i]>126)return false;
        return input.insert(value,capacity,paste,(unsigned)n,replace,frame);}
    return input.key(value,capacity,key,replace,frame,mods);
}
#endif
