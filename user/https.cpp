#include "native_tools.h"
#include "native_save_dialog.h"
#include "tls/download.h"
#ifndef HTTPS_ROOTS_HEADER
#define HTTPS_ROOTS_HEADER "build/tls/roots.h"
#endif
#include HTTPS_ROOTS_HEADER
static constinit native_https::Download download;
static NativeSurface surface;
static NativeFileDialog picker;
static NativeTextInput url_input,path_input;
static uint64_t window_id;
static char url_field[2049]="https://example.org/",path_field[256]="/home/download.html";
static unsigned frame=0,last_progress_frame=0;
static int focus=0;
static bool dirty=true,exiting=false,replace_field=true,keyboard_focus=false;

static void start_download(){if(!download.active()){if(download.begin(url_field,path_field,tls_roots,sizeof(tls_roots)))focus=4;dirty=true;}}
static void browse(){if(!download.active()&&!native_save_as(picker,path_field)){download.note("Could not open the file picker.");dirty=true;}}
static void action_button(int x,int y,int width,const char* label,bool enabled,int index){
    // Follow the control's corners; focus cues belong to keyboard navigation.
    // Keep a one-pixel gap around the button rather than drawing detached bars.
    if(enabled&&keyboard_focus&&focus==index&&!picker.window){
        surface.rounded(x-2,y-2,width+4,34,6,0xffb69bd9);
        surface.rounded(x-1,y-1,width+2,32,5,0xff1a1925);
    }
    tool_button(surface,x,y,width,label,enabled);
}
static void render(){
    surface.rect(0,0,surface.w,surface.h,0xff1a1925);
    surface.text(16,15,"HTTPS address",0xffb9aecb,0,12);
    tool_field(surface,url_input,url_field,36,focus==0&&!download.active(),replace_field);
    surface.text(16,84,"Save to",0xffb9aecb,0,12);
    tool_field(surface,path_input,path_field,105,focus==1&&!download.active(),replace_field,110);
    action_button(surface.w-116,105,100,"Browse...",!download.active(),2);
    action_button(16,157,116,"Download",!download.active(),3);
    action_button(144,157,90,"Cancel",download.active(),4);
    unsigned width=(unsigned)(surface.w-32);surface.rounded(16,214,width,10,4,0xff302a3c);
    unsigned progress=download.stage==native_https::Download::Complete?width:download.response.known_length?
        tool_progress(download.response.received,download.response.content_length,width):0;
    if(progress)surface.rounded(16,214,(int)progress,10,4,0xff9971cb);
    char count[128];wyzar_tls_snprintf(count,sizeof(count),"%lu bytes received%s",(unsigned long)download.response.received,
        download.response.known_length?"":" (64 MiB maximum)");surface.text(16,238,count,0xffb9aecb,surface.w-16,12);
    surface.text(16,273,download.message[0]?download.message:"Enter an HTTPS address and choose a new file name.",0xffeeebf8,surface.w-16,12);
    surface.text(16,307,"Certificate and hostname verification is required. Existing files are kept.",0xffb9aecb,surface.w-16,12);
    if((int64_t)native_call(222,window_id,0)<0)dirty=true;else dirty=false;
}
static void activate(){if(focus==2)browse();else if(focus==4){download.cancel();focus=3;dirty=true;}else start_download();}
static void event(const NativeEvent& e){
    if(e.type==7){download.cancel();picker.hide();exiting=true;return;}
    if(e.type==8){if(native_accept_resize(window_id,surface))dirty=true;return;}
    if(e.type==5){
        if(e.key==27){bool active=download.active();download.cancel();if(active)focus=3;dirty=true;return;}
        if(e.key=='\t'){keyboard_focus=true;int direction=(e.mods&2)?-1:1;do{focus=(focus+5+direction)%5;}while(download.active()?focus!=4:focus==4);replace_field=true;dirty=true;return;}
        if((e.mods&1)&&(e.key=='l'||e.key=='L')&&!download.active()){keyboard_focus=true;focus=0;replace_field=true;dirty=true;return;}
        if(e.key=='\r'||e.key=='\n'||(focus>=2&&e.key==' ')){keyboard_focus=true;activate();return;}
        if(download.active()||focus>1)return;
        char* value=focus?path_field:url_field;unsigned capacity=focus?sizeof(path_field):sizeof(url_field);
        NativeTextInput& input=focus?path_input:url_input;
        if((e.mods&1)&&(e.key=='v'||e.key=='V')){char pasted[2049];int64_t n=native_clipboard_get(pasted,sizeof(pasted));
            if(n>0){bool valid=true;for(int64_t i=0;i<n;++i)if((unsigned char)pasted[i]<32||(unsigned char)pasted[i]>126)valid=false;
                if(valid&&input.insert(value,capacity,pasted,(unsigned)n,replace_field,frame))dirty=true;}return;}
        if(input.key(value,capacity,e.key,replace_field,frame,e.mods))dirty=true;return;
    }
    if(e.type!=1||e.key!=1)return;
    keyboard_focus=false;dirty=true;
    if(tool_hit(e.x,e.y,144,157,90,30)&&download.active()){focus=3;download.cancel();return;}
    if(download.active())return;
    if(tool_hit(e.x,e.y,surface.w-116,105,100,30)){focus=2;browse();}
    else if(tool_hit(e.x,e.y,16,157,116,30)){focus=3;start_download();}
    else if(tool_hit(e.x,e.y,16,36,surface.w-32,30)||tool_hit(e.x,e.y,16,105,surface.w-142,30)){
        int next=e.y<90?0:1;bool previous=focus==next;focus=next;
        (focus?path_input:url_input).click(focus?path_field:url_field,replace_field,e.x-24,12,frame,previous,e.mods);}
    dirty=true;
}
extern "C" void _start(){
    file_info home{};if(sys_stat("/home",&home)!=0)sys_mkdir("/home",0);
    window_id=native_call(200,(uint64_t)"HTTPS Download",150,110,780,354);
    if(!window_id||window_id==(uint64_t)-1){native_call(60,1);for(;;){}}
    surface={(uint32_t*)native_call(203,window_id),780,354};
    if(!surface.pixels||surface.pixels==(uint32_t*)-1){native_call(60,1);for(;;){}}
    native_enable_resize(window_id,660,354,surface);
    while(!exiting){NativeEvent e{};unsigned budget=0;
        if(picker.window){while(budget++<64&&native_call(205,picker.window,(uint64_t)&e)){
            auto result=picker.event(e,frame);if(result!=NativeFileDialog::WAIT){if(result==NativeFileDialog::ACCEPT)native_copy(path_field,sizeof(path_field),picker.result);picker.hide();focus=1;dirty=true;break;}}
            if(picker.window){picker.tick(frame);if(picker.dirty)picker.render();}}
        while(budget++<64&&native_call(205,window_id,(uint64_t)&e))if(!picker.window||e.type==7||e.type==8)event(e);
        if(download.active()){auto previous=download.stage;download.step();if(!download.active()&&focus==4)focus=3;
            if(download.stage!=previous||frame-last_progress_frame>=6){last_progress_frame=frame;dirty=true;}}
        bool editing=!download.active()&&!picker.window;
        if(url_input.cursor.animate(surface,window_id,frame,editing&&focus==0,dirty))dirty=true;
        if(path_input.cursor.animate(surface,window_id,frame,editing&&focus==1,dirty))dirty=true;
        if(dirty)render();++frame;native_call(35,download.active()?1:16);
    }
    download.cleanup();picker.hide();native_call(202,window_id);native_call(60,0);for(;;){}
}
