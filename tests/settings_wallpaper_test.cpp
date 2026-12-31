#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#define NATIVE_HOST_TEST
#include "user/settings.cpp"
static std::map<std::string,std::vector<uint8_t>> files;static std::string reading;static uint64_t offset;
static bool save_failure;static unsigned upload_bytes,cancels,commits;static bool upload_busy;
static int test_mixer=65;
static StartButtonStyle saved_start_style=START_BLUE;
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e){
    switch(n){
    case 224:if(a==NativeAudio::Mixer)return test_mixer;
        if(a==NativeAudio::Volume){test_mixer=(test_mixer&256)|b;return test_mixer;}
        if(a==NativeAudio::Mute){test_mixer^=256;return test_mixer;}return -1;
    case 4:if(!files.count((char*)a))return -1;*(file_info*)b={};((file_info*)b)->type=1;((file_info*)b)->size=files[(char*)a].size();return 0;
    case 2:if(!files.count((char*)a))return -1;reading=(char*)a;offset=0;return 10;
    case 0:{auto& v=files[reading];unsigned count=c;if(count>v.size()-offset)count=v.size()-offset;memcpy((void*)b,v.data()+offset,count);offset+=count;return count;}
    case 3:case 222:return 0;
    case 138:if(save_failure)return -1;files[(char*)a]={(uint8_t*)b,(uint8_t*)b+c};return 0;
    case DESKTOP_SYSCALL:
        static int bar=TASKBAR_CLASSIC;
        if(b==TASKBAR_STYLE_GET)return bar;
        if(b==TASKBAR_STYLE_SET){if(save_failure||d>=TASKBAR_STYLE_COUNT)return -1;bar=d;return 0;}
        if(b==START_STYLE_GET)return saved_start_style;
        if(b==START_STYLE_SET){if(save_failure||d>=START_STYLE_COUNT)return -1;saved_start_style=(StartButtonStyle)d;return 0;}
        if(b==DESKTOP_INFO){*(DesktopInfo*)c={8,4,upload_busy,0,0,{"/share/wall.raw",WALL_STRETCH}};return 0;}
        if(b==WALLPAPER_BEGIN){upload_bytes=0;upload_busy=true;return 0;}
        if(b==WALLPAPER_WRITE){assert(d==upload_bytes&&e<=DESKTOP_CHUNK);upload_bytes+=e;return e;}
        if(b==WALLPAPER_CANCEL){++cancels;upload_busy=false;return 0;}
        if(b==WALLPAPER_COMMIT){assert(upload_bytes==128);++commits;upload_busy=false;return 0;}
        return -1;
    default:return -1;
    }
}
int main(int argc,char** argv){
    assert(argc==3);std::ifstream f(argv[1],std::ios::binary);assert(f);files["/home/blue.png"]={(std::istreambuf_iterator<char>(f)),{}};
    window=1;desktop={8,4,0,0,0,{"/share/wall.raw",WALL_STRETCH}};candidate=desktop.wallpaper;
    std::vector<uint32_t> canvas(860*660);surface={canvas.data(),860,660};page=WALLPAPER_PAGE;
    begin_load("/home/blue.png");assert(job==READING);while(job!=IDLE)work();assert(picture.pixels&&picture.width==2);
    candidate.mode=WALL_FIT;prepare_preview();while(preview_pending)preview_work();draw();
    FILE* out=fopen(argv[2],"wb");assert(out);fprintf(out,"P6\n860 660\n255\n");for(auto p:canvas){char rgb[]={(char)(p>>16),(char)(p>>8),(char)p};fwrite(rgb,1,3,out);}fclose(out);
    auto placement=SettingsLayout::current().mode(3);event({1,placement.x+8,placement.y+8,1,0,0});assert(candidate.mode==WALL_CENTER);
    candidate.mode=WALL_FIT;
    auto nav=SettingsLayout::current().navigation(SOUND_PAGE);event({1,nav.x+12,nav.y+12,1,0,0});assert(page==SOUND_PAGE);mixer=65;draw();
    out=fopen((std::string(argv[2])+"-sound.ppm").c_str(),"wb");assert(out);fprintf(out,"P6\n860 660\n255\n");for(auto p:canvas){char rgb[]={(char)(p>>16),(char)(p>>8),(char)p};fwrite(rgb,1,3,out);}fclose(out);
    auto slider=SettingsLayout::current().slider();event({1,slider.x+slider.w/2,slider.y+12,1,0,0});assert(volume_drag);
    event({3,surface.w+100,slider.y,1,0,0});assert((mixer&255)==100);
    event({3,-100,slider.y,1,0,0});assert((mixer&255)==0);event({2,0,0,1,0,0});assert(!volume_drag);
    auto mute_button=SettingsLayout::current().mute_button();event({1,mute_button.x+10,mute_button.y+10,1,0,0});assert(mixer&256);
    surface={canvas.data(),720,560};prepare_preview();settings_page(WALLPAPER_PAGE);while(preview_pending)preview_work();draw();
    auto l=SettingsLayout::current();assert(l.preview.h>0&&l.apply().x+l.apply().w<=surface.w&&l.mode(3).x+l.mode(3).w<=surface.w);
    apply();assert(job==UPLOADING);cancel();assert(cancels==1&&commits==0);
    save_failure=true;apply();while(job!=IDLE)work();assert(cancels==2&&commits==0&&!files.count("/etc/desktop.cfg"));
    save_failure=false;apply();while(job!=IDLE)work();assert(commits==1);
    auto& config=files["/etc/desktop.cfg"];WallpaperConfig parsed{};assert(wallpaper_config_parse((char*)config.data(),config.size(),parsed));assert(parsed.mode==WALL_FIT);
    auto* previous=picture.pixels;files["/home/bad.png"]={1,2,3};begin_load("/home/bad.png");while(job!=IDLE)work();assert(picture.pixels==previous);
    std::vector<uint8_t> raw(32);memcpy(raw.data(),"WRAW",4);raw[4]=raw[8]=2;
    for(unsigned i=16;i<32;i+=4){raw[i]=0x55;raw[i+1]=0x99;raw[i+2]=0xaa;raw[i+3]=255;}
    files["/share/wall.raw"]=raw;auto saved=files["/etc/desktop.cfg"];
    save_failure=true;begin_load("/share/wall.raw",true);while(job!=IDLE)work();assert(commits==1&&files["/etc/desktop.cfg"]==saved);
    save_failure=false;begin_load("/share/wall.raw",true);while(job!=IDLE)work();assert(commits==2&&candidate.mode==WALL_STRETCH);
    assert(picture.width==2&&picture.height==2&&picture.pixels[0]==0xffaa9955);
    auto& reset=files["/etc/desktop.cfg"];assert(wallpaper_config_parse((char*)reset.data(),reset.size(),parsed));assert(!strcmp(parsed.path,"/share/wall.raw")&&parsed.mode==WALL_STRETCH);
    nav=SettingsLayout::current().navigation(START_PAGE);
    event({1,nav.x+12,nav.y+12,1,0,0});assert(page==START_PAGE&&start_style==START_BLUE);
    draw();
    auto blue_choice=SettingsLayout::current().start_choice(START_BLUE);
    auto icon_choice=SettingsLayout::current().start_choice(START_ICON_ONLY);
    assert(blue_choice.w>=130&&icon_choice.x+icon_choice.w<=surface.w-28);
    assert(canvas[(blue_choice.y+35)*surface.w+blue_choice.x+16]==start_button_colors(START_BLUE).edge);
    assert(taskbar_style==TASKBAR_CLASSIC&&taskbar_style_parse("1\n",2)==TASKBAR_SOFT&&taskbar_style_parse("2",1)==TASKBAR_SOFT&&taskbar_style_parse(nullptr,0)==TASKBAR_SOFT&&taskbar_style_parse("0",1)==TASKBAR_CLASSIC);
    auto soft=SettingsLayout::current().bar_choice(1);
    event({1,soft.x+5,soft.y+5,1,0,0});assert(taskbar_style==TASKBAR_SOFT&&start_style==START_BLUE);
    save_failure=true;event({5,0,0,0x1044,0,0});assert(taskbar_save_failed&&taskbar_style==TASKBAR_SOFT);
    save_failure=false;event({5,0,0,0x1044,0,0});assert(!taskbar_save_failed&&taskbar_style==TASKBAR_CLASSIC);
    event({5,0,0,'\t',0,0});
    event({5,0,0,0x1043,0,0});assert(start_style==START_MUTED);
    for(unsigned style:{START_MUTED,START_ICON_ONLY,START_BLUE}){
        auto choice=SettingsLayout::current().start_choice(style);
        event({1,choice.x+12,choice.y+12,1,0,0});assert(start_style==(int)style&&saved_start_style==style);
    }
    save_failure=true;
    auto choice=SettingsLayout::current().start_choice(START_ICON_ONLY);
    event({1,choice.x+12,choice.y+12,1,0,0});assert(start_save_failed&&start_style==START_BLUE);
    assert(start_style_parse("1\n",2)==START_MUTED&&start_style_parse("2",1)==START_ICON_ONLY);
    assert(start_style_parse("3\n",2)==START_BLUE&&start_style_parse("21",2)==START_BLUE);
    image_free(&picture);puts("PASS: Settings preview, decode failure, bounded upload, cancel, atomic-save failure, apply and default reset");
}
