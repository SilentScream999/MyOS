#ifndef WYZAR_DESKTOP_PROTOCOL_H
#define WYZAR_DESKTOP_PROTOCOL_H
#include <stdint.h>
#include "selection_outline.h"
constexpr unsigned DESKTOP_SYSCALL=237;
constexpr uint64_t DESKTOP_MAX_PIXELS=8ull*1024*1024,DESKTOP_CHUNK=65536;
enum DesktopOperation { DESKTOP_INFO, WALLPAPER_BEGIN, WALLPAPER_WRITE, WALLPAPER_COMMIT,
    WALLPAPER_CANCEL, CAPTURE_BEGIN, CAPTURE_READ, CAPTURE_RELEASE,
    SNIP_TAKE_REQUEST, SNIP_CREATE_TOOL, SNIP_CREATE_OVERLAY, SNIP_SHOW_WINDOW, SNIP_SET_SELECTION,
    START_STYLE_GET, START_STYLE_SET, TASKBAR_STYLE_GET, TASKBAR_STYLE_SET };
enum TaskbarStyle : uint8_t { TASKBAR_CLASSIC, TASKBAR_SOFT, TASKBAR_STYLE_COUNT };
constexpr char taskbar_style_path[]="/etc/taskbar.cfg";
static TaskbarStyle taskbar_style_parse(const char* bytes,unsigned size){
    if(!bytes||(size!=1&&(size!=2||bytes[1]!='\n')))return TASKBAR_SOFT;
    return bytes[0]=='0'?TASKBAR_CLASSIC:TASKBAR_SOFT;
}
enum StartButtonStyle : uint8_t { START_BLUE, START_MUTED, START_ICON_ONLY, START_STYLE_COUNT };
constexpr char start_style_path[]="/etc/start.cfg";
static StartButtonStyle start_style_parse(const char* bytes,unsigned size) {
    if (!bytes || (size!=1 && (size!=2 || bytes[1]!='\n'))) return START_BLUE;
    unsigned value=(unsigned)(bytes[0]-'0');
    return value<START_STYLE_COUNT ? (StartButtonStyle)value : START_BLUE;
}
enum WallpaperMode : uint32_t { WALL_FILL,WALL_FIT,WALL_STRETCH,WALL_CENTER };
struct WallpaperConfig { char path[256]; uint32_t mode; };
struct DesktopInfo {
    uint32_t width,height,wallpaper_busy,capture_state; // capture: 0 none, 1 pending, 2 ready, 3 failed
    uint64_t capture_us;
    WallpaperConfig wallpaper;
};
// Backward compatible with the original one-line /etc/desktop.cfg.
static bool wallpaper_config_parse(const char* bytes,unsigned size,WallpaperConfig& out){
    if(!bytes||!size||size>280)return false;
    WallpaperConfig next{};next.mode=WALL_STRETCH;unsigned at=0,n=0;
    while(at<size&&bytes[at]!='\n'&&bytes[at]!='\r'){
        unsigned char c=bytes[at++];if(c<32||n==255)return false;next.path[n++]=c;
    }
    if(!n||next.path[0]!='/')return false;
    while(at<size&&(bytes[at]=='\n'||bytes[at]=='\r'))++at;
    if(at<size){const char* names[]={"fill","fit","stretch","center"};bool found=false;
        for(unsigned m=0;m<4;++m){unsigned j=0;while(names[m][j]&&at+j<size&&names[m][j]==bytes[at+j])++j;
            unsigned end=at+j;while(end<size&&(bytes[end]=='\n'||bytes[end]=='\r'))++end;
            if(!names[m][j]&&end==size){next.mode=m;found=true;break;}}
        if(!found)return false;
    }
    out=next;return true;
}
static const char* wallpaper_mode_name(unsigned mode){
    const char* names[]={"fill","fit","stretch","center"};return names[mode<4?mode:0];
}
struct WallpaperLayout { int x,y,w,h; };
static WallpaperLayout wallpaper_layout(unsigned sw,unsigned sh,unsigned w,unsigned h,unsigned mode){
    if(!sw||!sh||!w||!h||mode>WALL_CENTER)return {};
    int dw=w,dh=h;
    if(mode==WALL_CENTER){dw=sw;dh=sh;}
    else if(mode!=WALL_STRETCH){
        bool by_width=(uint64_t)w*sh<(uint64_t)h*sw;
        if(mode==WALL_FILL)by_width=!by_width;
        if(by_width){dw=w;dh=(uint64_t)sh*w/sw;}else{dh=h;dw=(uint64_t)sw*h/sh;}
        if(dw<1)dw=1;if(dh<1)dh=1;
    }
    return {((int)w-dw)/2,((int)h-dh)/2,dw,dh};
}
// Bilinear samples of premultiplied pixels; no resized intermediate image.
static uint32_t wallpaper_pixel(const uint32_t* pixels,unsigned sw,unsigned sh,WallpaperLayout r,int x,int y){
    if(!pixels||x<r.x||y<r.y||x>=r.x+r.w||y>=r.y+r.h)return 0xff171d30;
    int64_t fx=((2ll*(x-r.x)+1)*sw*128/r.w)-128;
    int64_t fy=((2ll*(y-r.y)+1)*sh*128/r.h)-128;
    if(fx<0)fx=0;if(fy<0)fy=0;
    unsigned sx=fx>>8,sy=fy>>8,ax=fx&255,ay=fy&255;
    if(sx>=sw-1){sx=sw-1;ax=0;}if(sy>=sh-1){sy=sh-1;ay=0;}
    unsigned nx=sx+(ax!=0),ny=sy+(ay!=0);uint32_t result=0xff000000;
    uint32_t a=pixels[(uint64_t)sy*sw+sx],b=pixels[(uint64_t)sy*sw+nx],c=pixels[(uint64_t)ny*sw+sx],d=pixels[(uint64_t)ny*sw+nx];
    unsigned alpha=(((a>>24)*(256-ax)+(b>>24)*ax)*(256-ay)+((c>>24)*(256-ax)+(d>>24)*ax)*ay+32768)>>16;
    for(unsigned s=0;s<24;s+=8){unsigned v=((((a>>s)&255)*(256-ax)+((b>>s)&255)*ax)*(256-ay)+(((c>>s)&255)*(256-ax)+((d>>s)&255)*ax)*ay+32768)>>16;
        unsigned bg=(0xff171d30>>s)&255;result|=(v+(bg*(255-alpha)+127)/255)<<s;}
    return result;
}
#endif
