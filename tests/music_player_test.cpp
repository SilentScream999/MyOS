#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#define NATIVE_HOST_TEST
#include "../user/music_player.cpp"
static std::map<std::string,std::vector<uint8_t>> files;
struct OpenFile {std::string path;uint64_t offset=0;};
static std::map<uint64_t,OpenFile> handles;
static uint64_t next_handle=10,queued,played;
static bool owned,device_paused,backpressure,read_error,device_error;
static unsigned closes,writes;
static unsigned app_gain=100,app_mute=0,global_changes=0;
static std::vector<int16_t> submitted;
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t,uint64_t){
    switch(n){
    case 4:if(!files.count((char*)a))return -1;*(file_info*)b={};((file_info*)b)->type=1;((file_info*)b)->size=files[(char*)a].size();return 0;
    case 2:if(!files.count((char*)a))return -1;handles[next_handle]={(char*)a,0};return next_handle++;
    case 8:assert(handles.count(a));handles[a].offset=b;return b;
    case 0:{if(read_error)return -1;assert(handles.count(a));auto& handle=handles[a];auto& bytes=files[handle.path];uint64_t count=c;
        assert(handle.offset<=bytes.size());if(count>bytes.size()-handle.offset)count=bytes.size()-handle.offset;
        memcpy((void*)b,bytes.data()+handle.offset,(size_t)count);handle.offset+=count;return count;}
    case 3:assert(handles.erase(a)==1);return 0;
    case 35:case 222:return 0;
    case 224:
        if(a==NativeAudio::Open){if(device_error)return -1;assert(!owned);owned=true;queued=played=0;submitted.clear();return c;}
        if(a==NativeAudio::TryWrite){assert(owned&&!device_paused);if(device_error)return -1;
            if(backpressure)return 0;unsigned count=c>1024?1024:(unsigned)c;queued+=count;++writes;
            submitted.insert(submitted.end(),(int16_t*)b,(int16_t*)b+count/2);return count;}
        if(a==NativeAudio::Pause){assert(owned);device_paused=b!=0;return 0;}
        if(a==NativeAudio::Close){assert(owned);owned=false;device_paused=false;++closes;return 0;}
        if(a==NativeAudio::Queued)return queued;
        if(a==NativeAudio::Played)return played;
        if(a==NativeAudio::StreamVolume){assert(owned);app_gain=(unsigned)b;app_mute=(unsigned)c;return 0;}
        if(a==NativeAudio::Volume||a==NativeAudio::Mute){++global_changes;return 0;}
        return 70;
    default:return -1;
    }
}
static void capture(const char* filename){std::ofstream out(filename,std::ios::binary);out<<"P6\n"<<surface.w<<" "<<surface.h<<"\n255\n";
    for(int i=0;i<surface.w*surface.h;++i){auto p=surface.pixels[i];char rgb[]={(char)(p>>16),(char)(p>>8),(char)p};out.write(rgb,3);}}
int main(int argc,char** argv){
    assert(argc>=2);std::vector<uint32_t> pixels(640*500);surface={pixels.data(),640,500};render();capture(argv[1]);
    assert(play_button().x+play_button().w/2==surface.w/2);
    assert(restart_button().x==surface.w-stop_button().x-stop_button().w);
    std::string long_path="/home/"+std::string(230,'W')+".mp3";
    native_copy(path,sizeof(path),long_path.c_str());char title[256];track_title(title,sizeof(title),416);
    assert(ui_text_width(ui_font_for_pixels(18),title)<=416&&strstr(title,"..."));path[0]=0;
    assert(native_music_file("/home/Track.MP3")&&!native_music_file("no.mp3.txt"));
    // Valid MPEG1 Layer III 128kbps/44.1kHz stereo frames with silent payload.
    auto& song=files["/home/Track.MP3"];
    for(int i=0;i<80;++i){size_t start=song.size();song.resize(start+417);song[start]=255;song[start+1]=251;song[start+2]=144;song[start+3]=0;}
    assert(load("/home/Track.MP3"));tick_audio();assert(stream&&decoded_frames&&writes);
    handle_event({1,volume_left()+86,surface.h-74,1,0,0});assert(volume_dragging&&(mixer&255)==50&&app_gain==50);
    handle_event({3,volume_left()+172,surface.h-74,1,0,0});assert((mixer&255)==100&&app_gain==100);
    handle_event({3,volume_left()-500,0,1,0,0});assert((mixer&255)==0&&app_gain==0);
    handle_event({2,volume_left()-500,0,1,0,0});assert(!volume_dragging);
    handle_event({3,volume_left()+86,surface.h-74,0,0,0});assert((mixer&255)==0);
    handle_event({1,volume_left()+86,surface.h-74,1,0,0});assert(volume_dragging);
    handle_event({3,volume_left()+172,surface.h-74,0,0,0});assert(!volume_dragging&&(mixer&255)==50);
    handle_event({5,0,0,'m',0,0});assert((mixer&256)&&app_mute==1);
    handle_event({5,0,0,'m',0,0});set_volume(100);assert(app_gain==100&&!app_mute&&!global_changes);
    auto frames=decoded_frames;auto count=writes;
    toggle_play();assert(paused&&device_paused);tick_audio();assert(decoded_frames==frames&&writes==count);
    render();std::string paused_shot=std::string(argv[1])+"-paused.ppm";capture(paused_shot.c_str());
    assert(!load("/missing.mp3")&&paused&&stream); // Invalid choice preserves playback.
    toggle_play();assert(!paused&&!device_paused);
    backpressure=true;tick_audio();frames=decoded_frames;tick_audio();assert(decoded_frames==frames);backpressure=false;
    for(int i=0;i<10000&&!finished;++i)tick_audio();assert(finished&&stream&&file>=0);
    assert(queued==80ull*1152*4); // Real decoder, partial PCM submissions, no lost samples.
    queued=0;tick_audio();assert(!stream&&file<0&&!owned);
    // Repeat restarts only after the output drains; stopping still releases it.
    handle_event({5,0,0,'r',0,0});assert(repeat_one);
    toggle_play();for(int i=0;i<10000&&!finished;++i)tick_audio();assert(finished&&owned);
    tick_audio();assert(finished&&owned); // Queued PCM must finish before repeating.
    queued=0;tick_audio();assert(file>=0&&!stream&&decoded_frames==0);
    tick_audio();assert(stream);toggle_play();assert(paused);
    handle_event({5,0,0,0x1100,0,0});assert(file>=0&&!paused&&decoded_frames==0);
    tick_audio();assert(stream);stop();tick_audio();assert(!owned&&file<0);
    handle_event({1,repeat_button().x+8,repeat_button().y+8,1,0,0});assert(!repeat_one);
    toggle_play();assert(file>=0);tick_audio();assert(stream);stop();assert(!owned&&file<0&&seconds==0);
    assert(load("/home/Track.MP3"));read_error=true;tick_audio();assert(file<0&&!stream);read_error=false;
    files["/home/junk.mp3"]=std::vector<uint8_t>(100000,42);assert(load("/home/junk.mp3"));
    for(int i=0;i<100&&file>=0;++i)tick_audio();assert(file<0&&!owned);
    files["/home/bad.mp3"]={'I','D','3',4,0,0,255,0,0,0};assert(!load("/home/bad.mp3"));
    assert(load("/home/Track.MP3"));device_error=true;tick_audio();assert(file<0&&!stream);device_error=false;
    auto& low=files["/home/low.mp3"];
    for(int i=0;i<10;++i){size_t start=low.size();low.resize(start+576);low[start]=255;low[start+1]=227;low[start+2]=136;low[start+3]=192;}
    assert(load("/home/low.mp3"));for(int i=0;i<10000&&!finished&&file>=0;++i)tick_audio();
    assert(finished&&stream&&resampler.rate==8000&&resampler.target==48000);
    assert(queued==10ull*576*6*4);queued=0;tick_audio();assert(!owned);
    // Header indexing uses sample counts rather than byte percentages (VBR),
    // yields between passes, and skips ID3 metadata independently of playback.
    auto& vbr=files["/home/variable.mp3"];vbr={'I','D','3',4,0,0,0,0,0,12};vbr.resize(22);
    uint64_t half_offset=0;
    for(int i=0;i<5000;++i){if(i==2500)half_offset=vbr.size();size_t begin=vbr.size();
        int bytes=i<2500?417:1044;vbr.resize(begin+bytes);vbr[begin]=255;vbr[begin+1]=251;vbr[begin+2]=i<2500?144:224;}
    assert(load("/home/variable.mp3"));tick_audio();assert(!index_ready&&index_file>=0);
    for(int i=0;i<10000&&!index_ready;++i)tick_audio();assert(index_ready&&total_samples==5000ull*1152&&index_rate==44100);
    assert(half_offset<vbr.size()/2); // Half the time is far from half the bytes.
    toggle_play();assert(paused);auto seek_writes=writes;
    handle_event({1,timeline_left()+timeline_width()/2,surface.h-181,1,0,0});assert(seek_dragging);
    handle_event({3,timeline_left()+timeline_width()*3/4,surface.h-181,1,0,0});assert(seek_dragging&&!seeking&&writes==seek_writes);
    handle_event({2,timeline_left()+timeline_width()/2,surface.h-181,1,0,0});assert(!seek_dragging&&seeking&&paused&&!stream&&!owned);
    uint64_t destination=(total_samples-1)/2;assert(seek_target==destination);
    for(int i=0;i<10000&&seeking;++i)tick_audio();assert(!seeking&&paused&&!stream&&writes==seek_writes);
    toggle_play();tick_audio();assert(stream&&!paused&&play_base==destination);
    played=resampler.target*4;update_playback_time();assert(play_position==destination+index_rate&&seconds==play_position/index_rate);
    // Backward, first-sample, end clamping, and scrubbing from a stopped file.
    seek_to(0);tick_audio();assert(play_base==0&&stream);
    seek_to(total_samples+123);for(int i=0;i<10000&&!finished;++i)tick_audio();assert(finished&&stream&&play_base==total_samples-1);
    assert(queued==4);queued=0;tick_audio();assert(file<0&&!owned);
    seek_to(1152*120);for(int i=0;i<10000&&!stream;++i)tick_audio();assert(stream&&play_base==1152*120);
    stop();assert(handles.empty());
    // Optional real encoded fixture proves reservoir preroll reproduces the
    // same PCM as decoding continuously, starting at the selected sample.
    if(argc>2){
        std::ifstream fixture(argv[2],std::ios::binary);assert(fixture);
        auto& bytes=files["/home/encoded.mp3"];bytes.assign(std::istreambuf_iterator<char>(fixture),{});
        mp3dec_t reference_decoder{};mp3dec_init(&reference_decoder);std::vector<int16_t> reference;
        for(size_t pos=0;pos<bytes.size();){mp3dec_frame_info_t info{};
            int count=mp3dec_decode_frame(&reference_decoder,bytes.data()+pos,bytes.size()-pos,decoded,&info);
            assert(info.hz==48000&&info.channels==2);if(count>0)reference.insert(reference.end(),decoded,decoded+count*2);
            if(info.frame_bytes<=0)break;pos+=info.frame_bytes;
        }
        assert(load("/home/encoded.mp3"));for(int i=0;i<10000&&!index_ready;++i)tick_audio();assert(index_ready);
        assert(total_samples*2==reference.size());uint64_t target=total_samples/2+123;seek_to(target);
        for(int i=0;i<10000&&(!stream||submitted.size()<2048);++i)tick_audio();
        assert(stream&&submitted.size()>=2048);
        for(unsigned i=0;i<2048;++i)assert(submitted[i]==reference[target*2+i]);
        stop();assert(handles.empty());
    }
    set_volume(150);assert((mixer&255)==100);set_volume(-50);assert((mixer&255)==0);
    assert(!global_changes);
    for(auto size:std::vector<std::pair<int,int>>{{480,400},{640,500},{960,720}}){
        pixels.assign(size.first*size.second,0);surface={pixels.data(),size.first,size.second};
        native_copy(path,sizeof(path),long_path.c_str());render();
        track_title(title,sizeof(title),surface.w-64);assert(ui_text_width(ui_font_for_pixels(18),title)<=surface.w-64);
        assert(play_button().x+play_button().w/2==surface.w/2);
        assert(volume_left()+86==surface.w/2);
        assert(restart_button().y>78+(surface.h-352>176?176:surface.h-352)+68);
        std::string shot=std::string(argv[1])+"-"+std::to_string(surface.w)+".ppm";capture(shot.c_str());
    }
    assert(closes>=2);puts("Music Player decode, VBR indexing, scrub, paused/backward/end seeks, partial writes, repeat, cleanup and centered rendering passed.");
}
