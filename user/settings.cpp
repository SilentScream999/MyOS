#include "native_audio.h"
#include "native_controls.h"
#include "native_file_dialog.h"
#include "native_desktop.h"
#include "native_dialog.h"
#define NATIVE_RUNTIME_MEMORY
#include "native_image_heap.h"
#include "src/gui/wallpaper.h"
#include "src/gui/start_button_visuals.h"
#include "settings_network.h"
#include "settings_wifi.h"
#include "src/core/system_about.h"
#include "src/core/process_info.h"

namespace {
constexpr uint32_t background=0xff1a1925,panel=0xff2b273b,ink=0xffeeebf8,muted=0xffb9aecb;
NativeSurface surface{};uint64_t window;NativeFileDialog picker;
DesktopInfo desktop{};WallpaperConfig candidate{};Image picture{};
enum SettingsPage { WALLPAPER_PAGE, SOUND_PAGE, START_PAGE, NETWORK_PAGE, ABOUT_PAGE };
SettingsPage page=WALLPAPER_PAGE;
constinit NetworkSettings network_settings{};
bool dirty=true,exiting=false;int64_t mixer=-1;
int start_style=-1,taskbar_style=-1;
bool taskbar_save_failed=false,taskbar_focus=false;
bool start_save_failed=false;
char message[192]="Choose a PNG or JPEG, then apply your preferred placement.";
#include "settings_about.h"
enum Job {IDLE,READING,DECODING,RAW_DECODING,UPLOADING,COMMITTING};Job job=IDLE;
bool reset_request=false;Image preparing{};uint64_t raw_done;
uint8_t* input;uint64_t input_size,input_done,fd=(uint64_t)-1;
char loading_path[256];uint32_t upload_row;alignas(16) uint32_t row_pixels[16384];
uint32_t preview_pixels[600*300];int preview_w,preview_h,preview_row;bool preview_pending=true;
void prepare_preview(){preview_row=0;preview_pending=true;dirty=true;}
void note(const char* text){native_copy(message,sizeof(message),text);dirty=true;}
void refresh(){
    int64_t next=NativeAudio::control(NativeAudio::Mixer);if(next!=mixer)dirty=true;mixer=next;
    if(page==START_PAGE){
        int64_t bar=native_desktop(window,TASKBAR_STYLE_GET);
        int value=bar>=0&&bar<TASKBAR_STYLE_COUNT?(int)bar:-1;
        if(value!=taskbar_style){taskbar_style=value;dirty=true;}
        int64_t style=native_desktop(window,START_STYLE_GET);
        int current=style>=0&&style<START_STYLE_COUNT?(int)style:-1;
        if(current!=start_style){start_style=current;dirty=true;}
    }
    if(page==NETWORK_PAGE&&network_settings.refresh())dirty=true;
    if(page==ABOUT_PAGE&&about_refresh())dirty=true;
}
void select_taskbar_style(unsigned style){
    taskbar_focus=true;
    taskbar_save_failed=native_desktop(window,TASKBAR_STYLE_SET,nullptr,style)!=0;
    refresh();dirty=true;
}
void select_start_style(unsigned style){
    taskbar_focus=false;
    start_save_failed=native_desktop(window,START_STYLE_SET,nullptr,style)!=0;
    refresh();
    dirty=true;
}
void cancel(){
    if(fd!=(uint64_t)-1)sys_close(fd);fd=-1;image_deallocate(input);input=nullptr;
    image_free(&preparing);reset_request=false;
    if(job==UPLOADING)native_desktop(window,WALLPAPER_CANCEL);job=IDLE;
}
void begin_load(const char* path,bool restore_default=false){
    if(job!=IDLE)return;
    file_info info{};
    if((!native_image_file(path)&&!restore_default)||sys_stat(path,&info)!=0||info.type!=1||!info.size||info.size>8ull*1024*1024){note("Image is unavailable or exceeds 8 MiB. Current wallpaper was kept.");return;}
    input=(uint8_t*)image_allocate(info.size);if(!input){note("Not enough image memory. Current wallpaper was kept.");return;}
    fd=sys_open(path,0);if(fd==(uint64_t)-1){cancel();note("Could not open the image.");return;}
    reset_request=restore_default;
    native_copy(loading_path,256,path);input_size=info.size;input_done=0;job=READING;note(restore_default?"Restoring default wallpaper...":"Loading preview...");
}
void apply(){
    if(job!=IDLE||!picture.pixels||!native_desktop_info(window,desktop))return;
    if((uint64_t)desktop.width*desktop.height>DESKTOP_MAX_PIXELS||desktop.width>16384){note("This display exceeds the supported 8 MP wallpaper limit.");return;}
    if(native_desktop(window,WALLPAPER_BEGIN,&candidate,0,sizeof(candidate))!=0){note("Wallpaper is busy or there is not enough memory. Try again.");return;}
    upload_row=0;job=UPLOADING;note("Preparing wallpaper...");
}
void work(){
    if(job==READING){
        uint64_t chunk=input_size-input_done;if(chunk>DESKTOP_CHUNK)chunk=DESKTOP_CHUNK;
        uint64_t n=sys_read(fd,(char*)input+input_done,chunk);
        if(!n||n>chunk){cancel();note("Image read failed. Current wallpaper was kept.");return;}
        input_done+=n;if(input_done==input_size){sys_close(fd);fd=-1;job=DECODING;}return;
    }
    if(job==DECODING){
        if(reset_request){
            bool valid=input_size>=16&&wallpaper_u32(input)==0x57415257&&wallpaper_u32(input+12)==0;
            unsigned w=valid?wallpaper_u32(input+4):0,h=valid?wallpaper_u32(input+8):0;
            valid=valid&&w&&h&&(uint64_t)w*h<=4ull*1024*1024&&(uint64_t)w*h<=(input_size-16)/4;
            if(!valid||!image_create(w,h,&preparing)){cancel();note("Default wallpaper could not be loaded. Current wallpaper was kept.");return;}
            raw_done=0;job=RAW_DECODING;return;
        }
        Image next{};bool ok=image_decode(input,input_size,&next,4ull*1024*1024);image_deallocate(input);input=nullptr;job=IDLE;
        if(!ok){note("Cannot decode image. Use PNG/JPEG up to 4 MP; current wallpaper was kept.");return;}
        image_free(&picture);picture=next;native_copy(candidate.path,256,loading_path);prepare_preview();note("Preview ready. Apply saves this choice for the next boot.");return;
    }
    if(job==RAW_DECODING){
        uint64_t total=(uint64_t)preparing.width*preparing.height,end=raw_done+16384;if(end>total)end=total;
        for(;raw_done<end;++raw_done)preparing.pixels[raw_done]=wallpaper_u32(input+16+raw_done*4)|0xff000000;
        if(end==total){
            image_deallocate(input);input=nullptr;image_free(&picture);picture=preparing;preparing={};
            native_copy(candidate.path,256,"/share/wall.raw");candidate.mode=WALL_STRETCH;
            reset_request=false;job=IDLE;prepare_preview();apply();
        }
        return;
    }
    if(job==UPLOADING){
        // One <=64 KiB slice per event-loop iteration; never scale on the compositor.
        unsigned rows=16384/desktop.width;if(rows>4)rows=4;
        if(rows>desktop.height-upload_row)rows=desktop.height-upload_row;
        auto r=wallpaper_layout(picture.width,picture.height,desktop.width,desktop.height,candidate.mode);
        for(unsigned y=0;y<rows;++y)for(unsigned x=0;x<desktop.width;++x)
            row_pixels[y*desktop.width+x]=wallpaper_pixel(picture.pixels,picture.width,picture.height,r,x,upload_row+y);
        uint64_t offset=(uint64_t)upload_row*desktop.width*4,bytes=(uint64_t)rows*desktop.width*4;
        if(native_desktop(window,WALLPAPER_WRITE,row_pixels,offset,bytes)!=(int64_t)bytes){cancel();note("Wallpaper upload failed. Current wallpaper was kept.");return;}
        upload_row+=rows;
        if(upload_row==desktop.height){
            char config[281];unsigned n=native_length(candidate.path);memcpy(config,candidate.path,n);config[n++]='\n';
            const char* mode=wallpaper_mode_name(candidate.mode);while(*mode)config[n++]=*mode++;config[n++]='\n';
            if(sys_replace("/etc/desktop.cfg",config,n)!=0){cancel();note("Could not save the setting. Current wallpaper was kept.");return;}
            if(native_desktop(window,WALLPAPER_COMMIT)!=0){cancel();note("Could not apply the wallpaper.");return;}
            job=COMMITTING;note("Applying wallpaper...");
        }
    }else if(job==COMMITTING&&native_desktop_info(window,desktop)&&!desktop.wallpaper_busy){job=IDLE;note("Wallpaper applied and saved.");}
}
#include "settings_view.h"

}
#ifndef NATIVE_HOST_TEST
extern "C" void _start(){
    native_wifi::Handshake live_handshake;native_wifi::Frames live_frames;native_wifi::Passphrase live_password;
    wifi_view::initialize(live_handshake,live_frames,live_password);
    window=native_call(200,(uint64_t)"Settings",140,70,860,660);
    if(window)surface={(uint32_t*)native_call(203,window),860,660};
    if(!surface.pixels){native_call(60,1);for(;;){}}
    native_enable_resize(window,720,560,surface);native_desktop_info(window,desktop);candidate=desktop.wallpaper;refresh();
    char document[256]{};
    if((int64_t)native_call(215,(uint64_t)document,sizeof(document))>0){
        if(NetworkSettings::text_equal(document,"network")||NetworkSettings::text_equal(document,"wifi")){settings_page(NETWORK_PAGE);network_settings.wireless=NetworkSettings::text_equal(document,"wifi");}
        else if(NetworkSettings::text_equal(document,"about"))settings_page(ABOUT_PAGE);
        else begin_load(document);
    }
    unsigned frame=0;
    uint64_t next_ui=0;
    while(!exiting){NativeEvent e{};
        // Keep the packet pump responsive without advancing UI timers at 1 kHz.
        if(wifi_view::tick())dirty=true;
        uint64_t now=wifi_client::now();
        if(now<next_ui&&!dirty&&wifi_view::active()){native_call(35,wifi_client::poll_delay_ms());continue;}
        next_ui=now+16;
        for(int n=0;n<64&&native_call(205,window,(uint64_t)&e);++n)if(!event(e))exiting=true;
        for(int n=0;n<64&&picker.window&&native_call(205,picker.window,(uint64_t)&e);++n){
            auto r=picker.event(e,frame);if(r==NativeFileDialog::ACCEPT){begin_load(picker.result);picker.hide();}else if(r==NativeFileDialog::CANCEL)picker.hide();}
        if(exiting)break;
        work();preview_work();if(network_settings.tick(frame))dirty=true;if(frame%30==0)refresh();
        settings_network_animate(frame);if(dirty)draw();
        if(picker.window){picker.tick(frame);if(picker.dirty)picker.render();}
        ++frame;native_call(35,wifi_view::active()?wifi_client::poll_delay_ms():job==IDLE&&(!preview_pending||page!=WALLPAPER_PAGE)?16:2);
    }
    picker.hide();network_settings.cancel_check();cancel();image_free(&picture);
    native_call(202,window);window=0;
    wifi_view::stop();native_call(60,0);for(;;){}
}
#endif
