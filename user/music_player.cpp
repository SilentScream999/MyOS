// Native, bounded-memory MP3 player. Decode work and PCM submission are
// incremental so the same thread can service windows and the common picker.
#include "native_ui.h"
#include "native_file_dialog.h"
#include "native_audio.h"
#include "audio_resampler.h"
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
extern "C" {
#include "third_party/minimp3/minimp3.h"
}
#ifndef NATIVE_HOST_TEST
extern "C" void* memmove(void* d,const void* s,size_t n) {
    if((uintptr_t)d<(uintptr_t)s)return memcpy(d,s,n);
    for(size_t i=n;i;--i)((uint8_t*)d)[i-1]=((const uint8_t*)s)[i-1];return d;
}
extern "C" int memcmp(const void* a,const void* b,size_t n) {
    for(size_t i=0;i<n;++i)if(((const uint8_t*)a)[i]!=((const uint8_t*)b)[i])return ((const uint8_t*)a)[i]-((const uint8_t*)b)[i];return 0;
}
#endif
static NativeSurface surface{};
static NativeFileDialog picker;
static uint64_t window_id;
static char path[256],message[192]="Open an MP3 file to get started.";
static bool dirty=true,exiting=false,paused=false,stream=false,eof=false,finished=false;
static int64_t file=-1;
static uint8_t input[65536];
static int16_t decoded[MINIMP3_MAX_SAMPLES_PER_FRAME],output[8192];
static unsigned remaining=0,pending=0,sent=0,seconds=0;
static uint64_t decoded_frames=0;
static int mixer=100,hovered=-1;
static bool volume_dragging=false;
static bool repeat_one=false;
static unsigned source_channels=0;
struct SeekPoint {uint64_t offset,sample;};
static SeekPoint seek_points[4096];
static unsigned seek_count=0,seek_stride=64,index_rate=0,index_remaining=0;
static uint64_t index_offset=0,index_samples=0,index_frames=0,total_samples=0;
static int64_t index_file=-1;
static uint8_t index_input[65536];
static mp3dec_t index_decoder;
static bool index_eof=false,index_ready=false,seeking=false,seek_dragging=false;
static uint64_t pcm_cursor=0,seek_target=0,play_base=0,play_position=0,seek_preview=0;
static void publish_volume(){if(stream)NativeAudio::control(NativeAudio::StreamVolume,mixer&255,bool(mixer&256));}
static mp3dec_t decoder;
static AudioResampler resampler{};
static NativeToolbarFocus toolbar_focus;
static const NativeToolbarButton open_button={10,10,76,32,NativeIcon::Open,"Open...","Open MP3 (Ctrl+O)"};
static void note(const char* value){native_copy(message,sizeof(message),value);dirty=true;}
static void release_audio(){
    // The service may briefly own the device while applying a mixer update.
    // Do not forget an owned stream until its close has actually run.
    if(stream)while(NativeAudio::control(NativeAudio::Close)==-2)native_call(35,2);
    if(file>=0)sys_close(file);
    if(index_file>=0)sys_close(index_file);
    index_file=-1;seeking=seek_dragging=false;
    file=-1;stream=false;paused=false;remaining=pending=sent=0;finished=false;
}
static void stop(){release_audio();seconds=0;pcm_cursor=play_base=play_position=0;note(path[0]?"Stopped. Press Play to restart.":"Open an MP3 file to get started.");}
static bool load(const char* candidate){
    file_info info{};
    if(candidate[0]!='/'||native_length(candidate)>=sizeof(path)||!native_music_file(candidate)||
       sys_stat(candidate,&info)!=0||info.type!=1||!info.size){note("Choose a readable MP3 file.");return false;}
    int64_t next=(int64_t)sys_open(candidate,0);
    if(next<0){note("Cannot open that MP3 file.");return false;}
    uint8_t header[10];unsigned done=0;
    while(done<10){int64_t n=(int64_t)sys_read(next,(char*)header+done,10-done);
        if(n<0||n>(int64_t)(10-done)){sys_close(next);note("Cannot read MP3 file.");return false;}
        if(!n)break;done+=(unsigned)n;}
    uint64_t start=0;
    if(done==10&&!memcmp(header,"ID3",3)){
        if((header[6]|header[7]|header[8]|header[9])&128){sys_close(next);note("Invalid ID3 tag size.");return false;}
        start=10+((uint32_t)header[6]<<21)+((uint32_t)header[7]<<14)+((uint32_t)header[8]<<7)+header[9];
    }
    if(start>=info.size||sys_lseek(next,start,0)<0){sys_close(next);note("MP3 contains no audio data.");return false;}
    release_audio();file=next;native_copy(path,sizeof(path),candidate);
    eof=false;finished=false;decoded_frames=0;seconds=0;source_channels=0;resampler={};mp3dec_init(&decoder);
    seek_count=0;seek_stride=64;index_rate=index_remaining=0;
    index_offset=start;index_samples=index_frames=total_samples=0;
    pcm_cursor=seek_target=play_base=play_position=0;index_eof=index_ready=false;mp3dec_init(&index_decoder);
    index_file=(int64_t)sys_open(path,0);
    if(index_file>=0&&sys_lseek(index_file,start,0)<0){sys_close(index_file);index_file=-1;}
    note("Opening audio output...");return true;
}
// Scan headers incrementally, independently of playback. Sample counts and
// offsets work for variable bitrate files; no whole-file allocation is needed.
static void tick_index(){
    if(index_file<0)return;
    for(unsigned work=0;work<128;++work){
        if(!index_eof&&index_remaining<16384){
            int64_t n=(int64_t)sys_read(index_file,(char*)index_input+index_remaining,sizeof(index_input)-index_remaining);
            if(n<0||n>(int64_t)(sizeof(index_input)-index_remaining))break;
            if(!n)index_eof=true;else index_remaining+=(unsigned)n;
        }
        if(!index_remaining){total_samples=index_samples;index_ready=total_samples&&index_rate;dirty=true;break;}
        mp3dec_frame_info_t info{};
        int samples=mp3dec_decode_frame(&index_decoder,index_input,index_remaining,nullptr,&info);
        if(samples>0){
            if(info.layer!=3||info.hz<8000||info.hz>48000||(index_rate&&index_rate!=(unsigned)info.hz))break;
            index_rate=info.hz;
            if(index_frames%seek_stride==0){
                if(seek_count==sizeof(seek_points)/sizeof(seek_points[0])){
                    for(unsigned i=0;i<seek_count/2;++i)seek_points[i]=seek_points[i*2];
                    seek_count/=2;seek_stride*=2;
                }
                if(index_frames%seek_stride==0)seek_points[seek_count++]={index_offset+(unsigned)info.frame_offset,index_samples};
            }
            index_samples+=(unsigned)samples;++index_frames;
        }
        unsigned consume=info.frame_bytes>0?(unsigned)info.frame_bytes:index_eof?index_remaining:index_remaining>4096?index_remaining-4096:0;
        if(!consume)break;
        index_offset+=consume;index_remaining-=consume;memmove(index_input,index_input+consume,index_remaining);
        if(work==127)return;
    }
    sys_close(index_file);index_file=-1;
}
static void seek_to(uint64_t sample){
    if(!index_ready||!seek_count)return;
    if(sample>=total_samples)sample=total_samples-1;
    // Decode at least one second before the destination to restore the MP3
    // bit reservoir, synthesis history, and overlapping samples without sound.
    uint64_t preroll=sample>index_rate?sample-index_rate:0;
    unsigned point=0;while(point+1<seek_count&&seek_points[point+1].sample<=preroll)++point;
    bool keep_paused=paused;
    if(file<0){file=(int64_t)sys_open(path,0);if(file<0){note("Could not reopen MP3 for seeking.");return;}}
    if(sys_lseek(file,seek_points[point].offset,0)<0){note("Could not seek in this MP3.");return;}
    if(stream)while(NativeAudio::control(NativeAudio::Close)==-2)native_call(35,2);
    stream=false;paused=keep_paused;remaining=pending=sent=0;eof=finished=false;
    decoded_frames=0;resampler={};resampler.rate=index_rate;mp3dec_init(&decoder);
    pcm_cursor=seek_points[point].sample;seek_target=play_base=play_position=sample;
    seconds=sample/index_rate;seeking=true;note("Seeking...");
}
static bool emit(int16_t left,int16_t right){
    if(pending+2>sizeof(output)/sizeof(output[0]))return false;
    output[pending++]=left;output[pending++]=right;return true;
}
static void fail(const char* value){release_audio();note(value);}
static void tick_audio(){
    tick_index();
    if(file<0||(paused&&!seeking))return;
    // At most sixteen frames per pass, with bounded reads and no wait for DMA
    // space. Even corrupt/junk files yield to input between passes.
    for(unsigned work=0;work<16;++work){
        if(pending){
            int64_t n=NativeAudio::control(NativeAudio::TryWrite,(uint64_t)(output+sent),(pending-sent)*2);
            if(n==-2||n==0)return;
            if(n<0||n>(int64_t)((pending-sent)*2)||(n&3)){fail("Audio output failed. Check Boot Log, then press Play to retry.");return;}
            sent+=(unsigned)n/2;if(sent<pending)return;pending=sent=0;
        }
        if(finished){
            int64_t queued=NativeAudio::control(NativeAudio::Queued,1);
            if(queued==-2)return;
            if(queued<0){fail("Could not finish audio playback.");return;}
            if(!queued){if(repeat_one)load(path);else {release_audio();if(index_ready){play_position=total_samples;seconds=total_samples/index_rate;}note("Playback finished. Press Play to listen again.");}}
            return;
        }
        if(!eof&&remaining<16384){
            int64_t n=(int64_t)sys_read(file,(char*)input+remaining,sizeof(input)-remaining);
            if(n<0||n>(int64_t)(sizeof(input)-remaining)){fail("Could not read MP3 file.");return;}
            if(!n)eof=true;else remaining+=(unsigned)n;
        }
        if(!remaining){
            if(!decoded_frames){fail("No decodable MP3 audio found.");return;}
            if(!resampler.finish(emit)){fail("Audio conversion failed.");return;}
            finished=true;continue;
        }
        // Open before consuming the first frame, so a transient busy response
        // cannot discard decoded samples or change decoder history.
        mp3dec_frame_info_t info{};
        mp3dec_t next=decoder;
        int samples=mp3dec_decode_frame(&next,input,remaining,decoded,&info);
        unsigned frame_samples=info.hz&&info.layer==3?hdr_frame_samples(input+info.frame_offset):0;
        if(seeking&&frame_samples&&pcm_cursor+frame_samples>seek_target&&samples>0){
            seeking=false;note(paused?"Paused. Space: resume.":"Playing MP3. Space: pause/resume. S: stop.");
            if(paused)return; // Keep this frame and decoder history for resume.
        }
        bool discard=frame_samples&&pcm_cursor+frame_samples<=seek_target;
        if(samples>0){
            if(info.layer!=3||(info.channels!=1&&info.channels!=2)||info.hz<8000||info.hz>48000){fail("Unsupported MP3 audio format.");return;}
            if(!discard&&!stream){
                int64_t rate=NativeAudio::control(NativeAudio::Open,0,info.hz==44100?44100:48000);
                if(rate==-2)return; // Retry next UI tick without consuming this frame.
                if(rate!=44100&&rate!=48000){fail("No supported audio output is available.");return;}
                stream=true;source_channels=info.channels;resampler.rate=info.hz;resampler.target=(unsigned)rate;note("Playing MP3. Space: pause/resume. S: stop.");
                publish_volume();
            }else if(!discard&&resampler.rate!=(unsigned)info.hz){fail("MP3 sample rate changed during playback.");return;}
            unsigned skip=seek_target>pcm_cursor?(unsigned)(seek_target-pcm_cursor):0;
            for(int i=discard?samples:(int)skip;i<samples;++i)if(!resampler.push(decoded[i*info.channels],decoded[i*info.channels+(info.channels==2?1:0)],emit)){
                fail("Audio conversion failed.");return;}
            decoded_frames+=(unsigned)samples;
        }
        pcm_cursor+=frame_samples;
        decoder=next;
        if(info.frame_bytes<=0){
            if(eof)remaining=0;
            else if(remaining>=16384){memmove(input,input+remaining-4096,4096);remaining=4096;}
        }else {remaining-=info.frame_bytes;memmove(input,input+info.frame_bytes,remaining);}
    }
}
static void toggle_play(){
    if(file<0){if(path[0])load(path);else note("Use Open to choose an MP3 file.");return;}
    if(!stream){paused=!paused;dirty=true;return;}
    int64_t result=NativeAudio::control(NativeAudio::Pause,paused?0:1);
    if(result==-2)return;
    if(result<0){fail("Could not change playback state.");return;}
    paused=!paused;note(paused?"Paused. Space: resume.":"Playing MP3. Space: pause/resume. S: stop.");
}
static void update_playback_time(){
    if(!stream||!resampler.rate)return;
    int64_t played=NativeAudio::control(NativeAudio::Played);
    if(played<0)return;
    uint64_t position=play_base+(uint64_t)played/4*resampler.rate/resampler.target;
    if(position!=play_position){play_position=position;seconds=position/resampler.rate;dirty=true;}
}
static void open_picker(){volume_dragging=seek_dragging=false;hovered=-1;dirty=true;if(!picker.show(false,path[0]?path:"/home/"))note("Could not open file browser.");}
static NativeToolbarButton play_button(){return {surface.w/2-62,surface.h-144,124,44,paused||file<0?NativeIcon::Play:NativeIcon::Pause,paused||file<0?"Play":"Pause","Play / pause (Space)"};}
static NativeToolbarButton stop_button(){return {surface.w/2+74,surface.h-144,48,44,NativeIcon::Stop,nullptr,"Stop (S)"};}
static NativeToolbarButton restart_button(){return {surface.w/2-122,surface.h-144,48,44,NativeIcon::Back,nullptr,"Restart (Home)"};}
static NativeToolbarButton repeat_button(){return {surface.w/2+134,surface.h-144,40,44,NativeIcon::Refresh,nullptr,"Repeat one (R)"};}
static void restart(){if(path[0])load(path);}
static void toggle_repeat(){repeat_one=!repeat_one;dirty=true;}
static void set_volume(int value){if(value<0)value=0;if(value>100)value=100;
    if((mixer&255)==value)return;
    mixer=(mixer&256)|value;publish_volume();dirty=true;}
static void toggle_mute(){mixer^=256;publish_volume();dirty=true;}
static int volume_left(){return surface.w/2-86;}
static int volume_percent(int pointer){return (pointer-volume_left())*100/172;}
static int timeline_width(){return surface.w>640?480:surface.w-96;}
static int timeline_left(){return (surface.w-timeline_width())/2;}
static uint64_t timeline_sample(int pointer){
    int x=pointer-timeline_left();if(x<0)x=0;if(x>timeline_width())x=timeline_width();
    return total_samples?(total_samples-1)*x/timeline_width():0;
}
static void format_time(uint64_t value,char* text){
    native_number(value/60,text);unsigned n=native_length(text);
    text[n++]=':';text[n++]='0'+value%60/10;text[n++]='0'+value%10;text[n]=0;
}
// NativeSurface clips only the right edge of centered text. Shorten filenames
// before centering so a long name cannot paint outside its content column.
static void track_title(char* title,unsigned capacity,int width){
    const char* name=path[0]?path:"Your next favorite starts here";
    for(const char* p=name;*p;++p)if(*p=='/')name=p+1;
    native_copy(title,capacity,name);
    const UiFont* font=ui_font_for_pixels(18);
    unsigned n=native_length(title);
    if(ui_text_width(font,title)<=width)return;
    while(n){title[--n]=0;if(n+3<capacity){title[n]='.';title[n+1]='.';title[n+2]='.';title[n+3]=0;
            if(ui_text_width(font,title)<=width)return;title[n]=0;}}
}
static void render(){
    surface.rect(0,0,surface.w,surface.h,0xff171923);
    surface.rect(0,0,surface.w,54,0xff242334);open_button.draw(surface,true,hovered==0);
    surface.text(104,19,"YOUR MUSIC",0xffb3aec5,surface.w-12,12);
    int art_y=78,art_size=surface.h-352;if(art_size<64)art_size=64;if(art_size>176)art_size=176;
    int art_x=(surface.w-art_size)/2;
    surface.rounded(art_x-6,art_y-6,art_size+12,art_size+12,22,0xff242334);
    surface.rounded(art_x,art_y,art_size,art_size,18,0xff302d46);
    native_draw_icon(surface,NativeIcon::Music,art_x+art_size/4,art_y+art_size/4,art_size/2,0xffc6b3f3);
    char title[256];track_title(title,sizeof(title),surface.w-64);
    surface.centered_text(32,art_y+art_size+14,surface.w-64,30,title,0xffeeebfa,18);
    surface.centered_text(24,art_y+art_size+46,surface.w-48,22,paused?"PAUSED":file>=0?(stream?"NOW PLAYING":"OPENING AUDIO"):path[0]?"READY TO REPLAY":"Open a local MP3 to start listening",stream&&!paused?0xffc6b3f3:0xffb3aec5,12);
    char time[32],duration[32];format_time(seek_dragging&&index_rate?seek_preview/index_rate:seconds,time);
    if(index_ready)format_time(total_samples/index_rate,duration);else native_copy(duration,sizeof(duration),"--:--");
    int column=timeline_width(),left=timeline_left(),timeline_y=surface.h-184;
    surface.rounded(left,timeline_y,column,6,3,0xff45425b);
    if(index_ready){
        uint64_t position=seek_dragging?seek_preview:play_position;
        if(position>total_samples)position=total_samples;
        int progress=position*column/total_samples;
        surface.rounded(left,timeline_y,progress,6,3,0xffbba4f4);
        surface.rounded(left+progress-5,timeline_y-2,10,10,5,0xffeee7ff);
    }
    surface.text(left,surface.h-173,time,0xffd5c8ed,left+80,14);
    const char* format=source_channels?(source_channels==2?(resampler.rate==44100?"MP3 / 44.1 kHz / Stereo":"MP3 / Stereo"):(resampler.rate==44100?"MP3 / 44.1 kHz / Mono":"MP3 / Mono")):"LOCAL MP3 AUDIO";
    surface.centered_text(left+80,surface.h-174,column-160,20,format,0xffb3aec5,12);
    surface.text(left+column-ui_text_width(ui_font_for_pixels(14),duration),surface.h-173,duration,0xffb3aec5,left+column,14);
    play_button().draw(surface,path[0],hovered==1,true);stop_button().draw(surface,file>=0,hovered==2);
    restart_button().draw(surface,path[0],hovered==3);
    auto repeat=repeat_button();
    if(hovered==4||repeat_one)surface.rounded(repeat.x,repeat.y,repeat.w,repeat.h,6,repeat_one?0xff44315f:0xff2c273b);
    native_draw_icon(surface,repeat.icon,repeat.x+(repeat.w-18)/2,repeat.y+(repeat.h-18)/2,18,repeat_one?0xffe3c9ff:0xffb3aec5);
    int x=volume_left()-80,y=surface.h-74;
    surface.text(x,y-4,(mixer&256)?"Unmute":"Mute",0xffc6bfd8,x+66,12);
    surface.rounded(volume_left(),y+1,172,6,3,0xff45425b);
    int volume=mixer&255;surface.rounded(volume_left(),y+1,volume*172/100,6,3,(mixer&256)?0xff45425b:0xffbba4f4);
    surface.rounded(volume_left()-7+volume*172/100,y-3,14,14,7,0xffeee7ff);
    char percent[24];native_number(volume,percent);unsigned len=native_length(percent);percent[len]='%';percent[len+1]=0;
    surface.text(x+268,y-4,percent,0xffc6bfd8,x+312,12);
    surface.centered_text(12,surface.h-51,surface.w-24,20,"Space: play/pause   Home: restart   R: repeat   M: mute",0xffb3aec5,12);
    surface.rect(0,surface.h-28,surface.w,28,0xff242334);
    const char* hint=hovered==0?open_button.hint:hovered==1?play_button().hint:hovered==2?stop_button().hint:hovered==3?restart_button().hint:hovered==4?repeat_button().hint:message;
    surface.text(12,surface.h-21,hint,0xffc6bfd8,surface.w-12,12);
    if(toolbar_focus.index>=0){
        NativeToolbarButton strip[]={open_button,restart_button(),play_button(),stop_button(),repeat_button()};
        toolbar_focus.draw(surface,strip[toolbar_focus.index]);
    }
    dirty=(int64_t)native_call(222,window_id)<0;
}
static void handle_event(const NativeEvent& e){
    if(e.type==7){volume_dragging=seek_dragging=false;exiting=true;return;}
    if(e.type==8){volume_dragging=seek_dragging=false;if(native_accept_resize(window_id,surface))dirty=true;return;}
    if(e.type==2){if(e.key&1){volume_dragging=false;if(seek_dragging){seek_dragging=false;seek_to(timeline_sample(e.x));}}return;}
    if(picker.window)return;
    if(toolbar_focus.event(e,5,[](int i){return i==0||i==4||(i==3?file>=0:path[0]!=0);},[](int i){
        if(i==0)open_picker();else if(i==1)restart();else if(i==2)toggle_play();else if(i==3)stop();else toggle_repeat();
    },dirty))return;
    if(e.type==5){if((e.mods&1)&&(e.key=='o'||e.key=='O'))open_picker();
        else if(e.key==' ')toggle_play();else if(e.key=='s'||e.key=='S')stop();
        else if(e.key=='m'||e.key=='M')toggle_mute();
        else if(e.key=='r'||e.key=='R')toggle_repeat();else if(e.key==0x1100)restart();
        else if(e.key=='+'||e.key=='=')set_volume((mixer&255)+5);else if(e.key=='-')set_volume((mixer&255)-5);return;}
    if(e.type==4){set_volume((mixer&255)+(e.delta>0?5:-5));return;}
    if(e.type==3){if(seek_dragging){
            seek_preview=timeline_sample(e.x);dirty=true;
            if(e.key&1)return;
            seek_dragging=false;seek_to(seek_preview);
        }
        if(volume_dragging){
            if(e.key&1){set_volume(volume_percent(e.x));return;}
            volume_dragging=false; // Release may have occurred outside this client.
        }
        int next=open_button.hit(e.x,e.y)?0:play_button().hit(e.x,e.y)?1:stop_button().hit(e.x,e.y)?2:restart_button().hit(e.x,e.y)?3:repeat_button().hit(e.x,e.y)?4:-1;
        if(next!=hovered){hovered=next;dirty=true;}return;}
    if(e.type!=1||e.key!=1)return;
    if(open_button.hit(e.x,e.y))open_picker();else if(play_button().hit(e.x,e.y))toggle_play();
    else if(stop_button().hit(e.x,e.y))stop();
    else if(restart_button().hit(e.x,e.y))restart();else if(repeat_button().hit(e.x,e.y))toggle_repeat();
    else if(index_ready&&e.y>=surface.h-192&&e.y<surface.h-174&&e.x>=timeline_left()-5&&e.x<=timeline_left()+timeline_width()+5){
        volume_dragging=false;seek_dragging=true;seek_preview=timeline_sample(e.x);dirty=true;
    }
    else if(e.y>=surface.h-84&&e.y<surface.h-54){int x=volume_left()-80;
        if(e.x>=x&&e.x<x+66)toggle_mute();
        else if(e.x>=volume_left()-7&&e.x<=volume_left()+179){volume_dragging=true;set_volume(volume_percent(e.x));}}
}
#ifndef NATIVE_HOST_TEST
extern "C" void _start(){
    window_id=native_call(200,(uint64_t)"Music Player",180,100,640,500);
    if(!window_id){native_call(60,1);for(;;){}}
    surface={(uint32_t*)native_call(203,window_id),640,500};
    if(!surface.pixels){native_call(60,1);for(;;){}}
    native_enable_resize(window_id,480,400,surface);
    char document[256]{};if((int64_t)native_call(215,(uint64_t)document,sizeof(document))>0)load(document);
    unsigned frame=0;
    while(!exiting){NativeEvent e{};unsigned n=0;
        while(n++<64&&native_call(205,window_id,(uint64_t)&e))handle_event(e);
        n=0;while(n++<64&&picker.window&&native_call(205,picker.window,(uint64_t)&e)){
            auto result=picker.event(e,frame);if(result==NativeFileDialog::ACCEPT){if(load(picker.result))picker.hide();else picker.tell(message);}
            else if(result==NativeFileDialog::CANCEL)picker.hide();}
        if(!exiting)tick_audio();
        if(frame%8==0)update_playback_time();
        if(dirty)render();if(picker.window){picker.tick(frame);if(picker.dirty)picker.render();}
        ++frame;native_call(35,file>=0&&!paused?8:32);
    }
    picker.hide();release_audio();native_call(60,0);for(;;){}
}
#endif
