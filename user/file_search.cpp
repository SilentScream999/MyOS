// Incremental, read-only filename search. Each update performs bounded traversal.
#include "native_tools.h"
#include "file_search_engine.h"
static FileSearch search;
static NativeSurface surface;
static uint64_t window_id;
static char root_field[256]="/home",query_field[128],message[192]="Search file and folder names, including hidden items.";
static NativeTextInput root_input,query_input;
static bool dirty=true,exiting=false,replace_field=true;
static unsigned frame=0,last_frame=0;
static int focus=1,selected=-1,scroll=0,last_click=-1;
static int visible(){int n=(surface.h-216)/32;return n>0?n:1;}
static void note(const char* value){native_copy(message,sizeof(message),value);dirty=true;}
static void bound(){int max=(int)search.count-visible();if(max<0)max=0;if(scroll<0)scroll=0;if(scroll>max)scroll=max;}
static void select(int index){if(index<0||index>=(int)search.count)return;selected=index;
    if(index<scroll)scroll=index;if(index>=scroll+visible())scroll=index-visible()+1;dirty=true;}
static void start_search(){
    if(search.active)return;
    if(!search.begin(root_field,query_field)){note("Enter an existing absolute folder path and text to find.");return;}
    selected=-1;scroll=0;focus=2;last_click=-1;note("Searching...");
}
static void open_selected(bool parent=false){
    if(selected<0||selected>=(int)search.count)return;auto& result=search.results[selected];char path[256];
    if(parent)tool_parent(result.path,path);else native_copy(path,256,result.path);
    if(tool_open(path,parent||result.type==2)<=0)note("Could not open the result. It may have moved or its app is unavailable.");
}
static void render(){
    surface.rect(0,0,surface.w,surface.h,0xff1a1925);
    surface.text(16,12,"Search in",0xffb9aecb,0,12);tool_field(surface,root_input,root_field,32,focus==0,replace_field);
    surface.text(16,72,"Name contains (ignores case)",0xffb9aecb,0,12);tool_field(surface,query_input,query_field,92,focus==1,replace_field);
    tool_button(surface,16,134,100,search.active?"Searching...":"Search",!search.active);
    tool_button(surface,126,134,90,"Cancel",search.active);
    tool_button(surface,226,134,90,"Open",selected>=0);
    tool_button(surface,326,134,120,"Open folder",selected>=0);
    surface.rect(16,176,surface.w-32,24,0xff222131);surface.text(24,181,"Matching files and folders",0xffb9aecb,0,12);
    for(int row=0;row<visible()&&scroll+row<(int)search.count;++row){int index=scroll+row,y=200+row*32;auto& result=search.results[index];
        if(index==selected)surface.rect(16,y,surface.w-32,32,0xff443454);
        if(result.type==2)surface.folder(23,y+3,26);else surface.file_icon(result.path,23,y+3);
        surface.text(62,y+8,result.path,0xffeeebf8,surface.w-24,12);
    }
    surface.rect(0,surface.h-28,surface.w,28,0xff222131);surface.text(16,surface.h-21,message,0xffb9aecb,surface.w-16,12);
    if(focus==2)native_focus_ring(surface,14,174,surface.w-28,surface.h-204);
    if((int64_t)native_call(222,window_id,0)<0)dirty=true;else dirty=false;
}
static void progress(){
    bool was=search.active;unsigned before=search.count;search.step();
    if(before!=search.count||was!=search.active||frame%15==0){
        char line[192],number[24];native_number(search.count,number);native_copy(line,sizeof(line),number);
        unsigned n=native_length(line);native_copy(line+n,sizeof(line)-n," matches; ");native_number(search.visited,number);
        n=native_length(line);native_copy(line+n,sizeof(line)-n,number);n=native_length(line);
        native_copy(line+n,sizeof(line)-n,search.active?" items checked. Searching...":search.cancelled?" checked. Cancelled; partial results.":search.truncated?" checked. Result limit reached.":" items checked. Done.");
        if(search.skipped){n=native_length(line);native_copy(line+n,sizeof(line)-n," Some folders/items could not be searched.");}note(line);
    }
}
static void handle_event(const NativeEvent& e){
    if(e.type==7){search.cancel();exiting=true;return;}
    if(e.type==8){if(native_accept_resize(window_id,surface)){bound();dirty=true;}return;}
    if(e.type==4){scroll-=e.delta*3;bound();dirty=true;return;}
    if(e.type==5){
        if(e.key==27){search.cancel();note("Cancelled. Partial results are kept.");return;}
        if(e.key=='\t'){focus=(focus+((e.mods&2)?2:1))%3;replace_field=true;dirty=true;return;}
        if((e.mods&1)&&(e.key=='l'||e.key=='L')){focus=0;replace_field=true;dirty=true;return;}
        if((e.mods&1)&&(e.key=='f'||e.key=='F')){focus=1;replace_field=true;dirty=true;return;}
        if(e.key=='\n'||e.key=='\r'||(focus==2&&e.key==' ')){if(focus==2&&selected>=0)open_selected(e.mods&4);else start_search();return;}
        if(focus==2){if(e.key==0x1041)select(selected<0?0:selected-1);else if(e.key==0x1042)select(selected+1);
            else if((e.mods&1)&&(e.key=='c'||e.key=='C')&&selected>=0)native_clipboard_set(search.results[selected].path,native_length(search.results[selected].path));return;}
        if(tool_input_key(focus==0?root_input:query_input,focus==0?root_field:query_field,focus==0?256:128,e.key,e.mods,replace_field,frame))dirty=true;
        return;
    }
    if(e.type!=1||e.key!=1)return;
    if(tool_hit(e.x,e.y,16,32,surface.w-32,30)||tool_hit(e.x,e.y,16,92,surface.w-32,30)){
        int next=e.y<70?0:1;bool had=focus==next;focus=next;
        (focus==0?root_input:query_input).click(focus==0?root_field:query_field,replace_field,e.x-24,12,frame,had,e.mods);dirty=true;return;}
    if(tool_hit(e.x,e.y,16,134,100,30))start_search();
    else if(tool_hit(e.x,e.y,126,134,90,30)){search.cancel();note("Cancelled. Partial results are kept.");}
    else if(tool_hit(e.x,e.y,226,134,90,30))open_selected();
    else if(tool_hit(e.x,e.y,326,134,120,30))open_selected(true);
    else if(tool_hit(e.x,e.y,16,200,surface.w-32,visible()*32)){
        int index=scroll+(e.y-200)/32;if(index<(int)search.count){bool twice=last_click==index&&frame-last_frame<=30;
            select(index);focus=2;last_click=index;last_frame=frame;if(twice){last_click=-1;open_selected();}}}
}
#ifndef NATIVE_HOST_TEST
extern "C" void _start(){
    window_id=native_call(200,(uint64_t)"File Search",140,100,820,540);
    if(!window_id){native_call(60,1);for(;;){}}
    surface={(uint32_t*)native_call(203,window_id),820,540};if(!surface.pixels){native_call(60,1);for(;;){}}
    native_enable_resize(window_id,560,360,surface);
    char initial[256]{};file_info info{};
    if((int64_t)native_call(215,(uint64_t)initial,sizeof(initial))>0&&sys_stat(initial,&info)==0&&info.type==2)native_copy(root_field,256,initial);
    while(!exiting){NativeEvent event{};unsigned budget=0;
        while(budget++<64&&native_call(205,window_id,(uint64_t)&event))handle_event(event);
        if(search.active)progress();
        dirty|=root_input.cursor.animate(surface,window_id,frame,focus==0,dirty);
        dirty|=query_input.cursor.animate(surface,window_id,frame,focus==1,dirty);
        if(dirty)render();++frame;native_call(35,search.active?1:16);}
    native_call(202,window_id);native_call(60,0);for(;;){}
}
#endif
