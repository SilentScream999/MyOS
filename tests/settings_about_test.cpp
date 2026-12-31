#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#define NATIVE_HOST_TEST
#include "user/settings.cpp"
static bool unavailable=false,fail_clip=false,rtx=true,complete=true;
static uint64_t tick=3723000;
static std::string clipboard,app,document;
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t,uint64_t){
    if(n==222||n==224)return 0;
    if(n==SYS_PLATFORM_CLOCK&&a==PLATFORM_CLOCK_MONOTONIC_MS)return tick;
    if(n==217&&a==0){if(fail_clip)return -1;clipboard.assign((char*)b,c);return 0;}
    if(n==216){app=(char*)a;document=(char*)b;return 2;}
    if(n==4&&!unavailable&&!strcmp((char*)a,"/share/about-notices.txt")){*(file_info*)b={};((file_info*)b)->type=1;return 0;}
    if(unavailable)return -1;
    if(n==SYS_SYSTEM_ABOUT){
        assert(b==sizeof(SystemAbout));SystemAbout x{};
        x.version=SYSTEM_ABOUT_VERSION;x.abi=45;x.firmware=ABOUT_FW_UEFI64;
        x.usable_ram_bytes=32ull<<30;x.uptime_ms=tick;
        strcpy(x.cpu,"AMD Ryzen 7 9800X3D 8-Core Processor");
        strcpy(x.build,"Dec 30 2026 17:42:00");*(SystemAbout*)a=x;return 0;
    }
    if(n==227){
        CpuTopology x{};x.count=16;x.core_count=8;x.complete=complete;*(CpuTopology*)a=x;return 0;
    }
    if(n==228){
        assert(b==sizeof(GpuSnapshot));GpuSnapshot x{};x.info.device=rtx?GPU_RTX5080:0;
        x.info.accelerated=rtx;x.display.video_mib=rtx?16384:0;*(GpuSnapshot*)a=x;return 0;
    }
    if(n==DESKTOP_SYSCALL&&b==DESKTOP_INFO){*(DesktopInfo*)c={2560,1440,0,0,0,{}};return 0;}
    if(n==137){assert(!strcmp((char*)a,"/"));fs_info f{};f.total_bytes=64ull<<30;f.free_bytes=48ull<<30;*(fs_info*)b=f;return 0;}
    return -1;
}
static void capture(const char* path){
    FILE* f=fopen(path,"wb");assert(f);fprintf(f,"P6\n%d %d\n255\n",surface.w,surface.h);
    for(int i=0;i<surface.w*surface.h;++i){uint32_t p=surface.pixels[i];char rgb[]={(char)(p>>16),(char)(p>>8),(char)p};fwrite(rgb,1,3,f);}fclose(f);
}
int main(int argc,char** argv){
    assert(argc==2);std::vector<uint32_t> pixels(860*660);surface={pixels.data(),860,660};window=1;
    auto nav=SettingsLayout::current().navigation(ABOUT_PAGE);
    event({1,nav.x+9,nav.y+9,1,0,0});assert(page==ABOUT_PAGE&&about_system_ok);
    char text[128];about_value(AB_DRIVER,text,sizeof(text));assert(!strcmp(text,"NVIDIA accelerated / 16.0 GiB"));
    about_value(AB_BOOT,text,sizeof(text));assert(!strcmp(text,"UEFI (64-bit)"));
    about_value(AB_TOPO,text,sizeof(text));assert(!strcmp(text,"8 cores / 16 threads online"));
    about_value(AB_UPTIME,text,sizeof(text));assert(!strcmp(text,"1h 2m 3s"));
    draw();capture(argv[1]);
    event({5,0,0,'c',1,0});assert(clipboard.find("AMD Ryzen 7 9800X3D")!=std::string::npos&&clipboard.find("48.0 GiB free / 64.0 GiB")!=std::string::npos&&clipboard.find("ABI 45")!=std::string::npos);
    fail_clip=true;event({5,0,0,'c',1,0});assert(strstr(about_note,"Could not"));fail_clip=false;
    event({5,0,0,9,0,0});assert(about_focus==1);event({5,0,0,13,0,0});assert(app=="/bin/notepad.wiz"&&document=="/share/about-notices.txt");
    event({5,0,0,9,0,0});event({5,0,0,13,0,0});assert(app=="/bin/browser.wiz"&&document=="https://github.com/SilentScream999/MyOS");
    surface={pixels.data(),720,560};rtx=false;complete=false;about_force=true;refresh();draw();
    capture((std::string(argv[1])+"-compact.ppm").c_str());
    about_value(AB_DRIVER,text,sizeof(text));assert(!strcmp(text,"Software rendering"));
    about_value(AB_TOPO,text,sizeof(text));assert(!strcmp(text,"16 threads online"));
    for(int i=0;i<3;++i){
        auto r=about_button(SettingsLayout::current(),i);assert(r.x>=0&&r.y>=0&&r.x+r.w<=surface.w&&r.y+r.h<=surface.h);
        assert(settings_hit(r.x+5,r.y+5)==60+i);
    }
    unavailable=true;about_force=true;refresh();draw();
    for(int i=0;i<AB_FIELD_COUNT;++i){about_value((AboutField)i,text,sizeof(text));assert(!strcmp(text,"Unavailable"));}
    event({5,0,0,'2',1,0});assert(page==SOUND_PAGE);
    event({5,0,0,'5',1,0});assert(page==ABOUT_PAGE);
    puts("PASS: AboutOS hardware rendering, unknown data, clipboard, navigation, notices and GitHub actions, compact layout");
}
