/* Native Doomgeneric adapter. GPL-2.0-or-later. */
#include "libc/doom_libc.h"
#define NATIVE_HOST_TEST
#include "user/native_file_dialog.h"
#include "src/gui/game_input.h"
#include "src/gui/relative_input.h"
#include "iwad.h"
#include "doomgeneric.h"
extern "C" {
#include "doomkeys.h"
#include "d_event.h"
#include "i_system.h"
#include "doomstat.h"
void doom_sound_pump(void);
void doom_sound_close(void);
const char* doom_sound_notice(void);
}
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e){return doom_call(n,a,b,c,d,e);}
static uint64_t window;
static uint32_t* pixels;
static NativeFileDialog picker;
static char wad_path[256];
static char save_dir[256];
static GameInput input{};
static bool previous[256];
static RelativeInput pointer{};
static int64_t mouse_x;
static bool click_held;
static unsigned mouse_buttons;
static void poll_events(){NativeEvent e{};for(unsigned i=0;i<64&&native_call(205,window,(uint64_t)&e);++i)if(e.type==7)doom_platform_exit(0);}
static bool snapshot(){if(native_call(231,window,(uint64_t)&input,sizeof(input))){doom_log("Doom requires WyzarOS ABI 20.\n");doom_platform_exit(1);}return input.focused;}
extern "C" void doom_platform_exit(int code){doom_sound_close();if(window)native_call(202,window);native_call(60,code);for(;;){}}
extern "C" void doom_fatal(const char*message){
    doom_sound_close();if(!pixels)doom_platform_exit(1);
    NativeSurface surface{pixels,640,400};surface.rect(0,0,640,400,0xff18202a);
    surface.text(24,24,"Doom could not continue",0xffffb3a8);
    char line[72];int y=64;unsigned used=0;
    for(const char*p=message;;++p){if(!*p||*p=='\n'||used==64){line[used]=0;surface.text(24,y,line,0xffffffff);y+=22;used=0;if(!*p||y>320)break;if(*p=='\n')continue;}line[used++]=*p;}
    surface.text(24,366,"Close this window to exit.",0xffd0d6dd);native_call(222,window,0);
    for(;;){poll_events();native_call(35,30);}
}
extern "C" void DG_Init(){
    if(!window){window=native_call(200,(uint64_t)"Doom",80,90,640,400);pixels=(uint32_t*)native_call(203,window);}
    if(!window||!pixels)doom_platform_exit(1);
}
extern "C" void DG_DrawFrame(){
    poll_events();doom_sound_pump();
    for(unsigned i=0;i<640*400;++i)pixels[i]=DG_ScreenBuffer[i]|0xff000000u;
    if(gamestate==GS_LEVEL&&!menuactive&&!pointer.captured){
        NativeSurface surface{pixels,640,400};surface.rect(0,376,640,24,0xff18202a);
        surface.text(8,381,"Click to capture mouse. Esc releases it.",0xffd0d6dd);
    }
    if(const char*notice=doom_sound_notice()){
        NativeSurface surface{pixels,640,400};surface.rect(0,0,640,24,0xff18202a);
        surface.text(8,4,notice,0xffffd7a0,632,12);
    }
    // Immutable publication can be deferred; the next game frame retries.
    native_call(222,window,0);
}
extern "C" uint32_t DG_GetTicksMs(){snapshot();return(uint32_t)input.tick_ms;}
extern "C" void doom_io_service(){
    static uint32_t last;
    uint32_t now=DG_GetTicksMs();if((uint32_t)(now-last)<4)return;last=now;
    poll_events();doom_sound_pump();
}
extern "C" void DG_SleepMs(uint32_t ms){
    do{poll_events();doom_sound_pump();uint32_t part=ms>10?10:ms?ms:1;
        native_call(35,part);if(ms<=part)break;ms-=part;
    }while(ms);
}
extern "C" void DG_SetWindowTitle(const char*title){(void)title;}
static unsigned translate(unsigned u){
    if(u>=4&&u<=29)return 'a'+u-4;
    if(u>=0x1e&&u<=0x26)return '1'+u-0x1e;
    if(u>=0x3a&&u<=0x43)return KEY_F1+u-0x3a;
    switch(u){case 0x27:return '0';case 0x28:case 0x58:return KEY_ENTER;case 0x29:return KEY_ESCAPE;
        case 0x2a:return KEY_BACKSPACE;case 0x2b:return KEY_TAB;case 0x2c:return KEY_USE;
        case 0x2d:return '-';case 0x2e:return '=';case 0x36:return ',';case 0x37:return '.';
        case 0x44:return KEY_F11;case 0x45:return KEY_F12;case 0x48:return KEY_PAUSE;
        case 0x4f:return KEY_RIGHTARROW;case 0x50:return KEY_LEFTARROW;case 0x51:return KEY_DOWNARROW;case 0x52:return KEY_UPARROW;
        case 0xe0:case 0xe4:return KEY_FIRE;case 0xe1:case 0xe5:return KEY_RSHIFT;case 0xe2:case 0xe6:return KEY_RALT;default:return 0;}
}
extern "C" int DG_GetKey(int*pressed,unsigned char*key){
    poll_events();snapshot();bool now[256]{};
    for(unsigned u=0;u<256;++u)if(input.keys[u/8]&(1u<<(u&7))){unsigned k=translate(u);if(k)now[k]=true;}
    // WASD movement, E/use and Ctrl/fire supplement the original bindings.
    if(gamestate==GS_LEVEL&&!menuactive){
        if(now['w']){now[KEY_UPARROW]=true;now['w']=false;}if(now['s']){now[KEY_DOWNARROW]=true;now['s']=false;}
        if(now['a']){now[KEY_STRAFE_L]=true;now['a']=false;}if(now['d']){now[KEY_STRAFE_R]=true;now['d']=false;}
        if(now['e']){now[KEY_USE]=true;now['e']=false;}
    }
    bool was_captured=pointer.captured;
    native_call(232,window,(uint64_t)&pointer,sizeof(pointer),0);
    bool playing=input.focused&&gamestate==GS_LEVEL&&!menuactive&&!now[KEY_ESCAPE];
    bool click=bool(input.buttons&1);
    if(pointer.captured&&!playing)native_call(232,window,(uint64_t)&pointer,sizeof(pointer),2);
    if(playing&&!pointer.captured&&click&&!click_held){
        native_call(232,window,(uint64_t)&pointer,sizeof(pointer),1);
        mouse_x=pointer.x;was_captured=false;
    }
    int64_t motion=pointer.captured&&was_captured?pointer.x-mouse_x:0;
    // Bound conversion into Doom's fixed-point event without losing ordinary counts.
    if(motion>8191)motion=8191;if(motion< -8191)motion=-8191;
    int dx=(int)motion;
    unsigned buttons=pointer.captured?pointer.buttons:0;
    if(dx||buttons!=mouse_buttons){event_t e{};e.type=ev_mouse;e.data1=buttons;e.data2=dx*4;e.data3=0;D_PostEvent(&e);}
    mouse_buttons=buttons;mouse_x=pointer.x;click_held=click;
    for(unsigned k=1;k<256;++k)if(now[k]!=previous[k]){previous[k]=now[k];*pressed=now[k];*key=k;return 1;}
    return 0;
}
static bool valid_wad(const char*path){
    file_info info{};if(sys_stat(path,&info)||info.type!=1||info.size<12||info.size>128ull*1024*1024)return false;
    FILE*f=fopen(path,"rb");if(!f)return false;uint32_t header[3];bool ok=fread(header,1,12,f)==12;fclose(f);
    if(!ok||memcmp(header,"IWAD",4))return false;
    return header[1]>0&&header[1]<=65536&&header[2]<=info.size&&uint64_t(header[1])*16<=info.size-header[2];
}
static bool choose_wad(){
    if(native_call(215,(uint64_t)wad_path,sizeof(wad_path))>0){if(!valid_wad(wad_path))doom_fatal("The selected file is not a supported IWAD.");return true;}
    if(doom_find_iwad(wad_path,sizeof(wad_path),[](const char*dir,unsigned i,char*name){
        uint64_t size,type;return sys_readdir(dir,i,name,&size,&type)==1;
    },valid_wad))return true;
    NativeSurface surface{pixels,640,400};surface.rect(0,0,640,400,0xff18202a);
    surface.text(28,30,"Doom needs a game data file (IWAD).",0xffffffff);
    surface.text(28,64,"Choose doom1.wad, doom.wad, doom2.wad",0xffd0d6dd);
    surface.text(28,88,"or a compatible Freedoom IWAD in the file picker.",0xffd0d6dd);
    surface.text(28,132,"Game data is separate from this GPL engine.",0xffd0d6dd);
    native_call(222,window,0);
    if(!picker.show(false,"/home/"))return false;
    for(unsigned frame=0;;++frame){poll_events();NativeEvent e{};
        for(unsigned i=0;i<64&&native_call(205,picker.window,(uint64_t)&e);++i){auto r=picker.event(e,frame);
            if(r==NativeFileDialog::CANCEL){picker.hide();return false;}
            if(r==NativeFileDialog::ACCEPT){native_copy(wad_path,sizeof(wad_path),picker.result);
                if(valid_wad(wad_path)){picker.hide();return true;}
                picker.tell("Choose a valid Doom IWAD (not a patch WAD).");
            }}
        picker.tick(frame);if(picker.dirty)picker.render();native_call(35,16);
    }
}
extern "C" void doom_main(){
    DG_Init();if(!choose_wad())doom_platform_exit(0);
    native_call(83,(uint64_t)"/home/doom",0755);
    native_call(83,(uint64_t)"/home/doom/saves",0755);
    native_call(80,(uint64_t)"/home/doom");
    const char*name=strrchr(wad_path,'/');name=name?name+1:wad_path;
    if(strlen(name)>160)doom_fatal("The IWAD filename is too long for a save directory.");
    snprintf(save_dir,sizeof(save_dir),"/home/doom/saves/%s/",name);
    char*argv[]={(char*)"doom",(char*)"-iwad",wad_path,(char*)"-savedir",save_dir,(char*)"-nogui",nullptr};
    doomgeneric_Create(6,argv);
    for(;;){doomgeneric_Tick();native_call(35,1);}
}
// The loader enters with a raw stack, not a C call frame. Align before calling C++.
__asm__(".global _start\n_start:\n xor %rbp,%rbp\n andq $-16,%rsp\n call doom_main\n ud2\n");
