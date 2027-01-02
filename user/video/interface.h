#ifndef WYZAR_VIDEO_INTERFACE_H
#define WYZAR_VIDEO_INTERFACE_H
#include "src/gui/volume_popup.h"
static bool want_open,want_pause,want_stop,want_fullscreen,picker_resume;
static int seek_delta,keyboard_control=-1;
static int64_t seek_click=-1;
static void show_controls(){
    interaction_at=video_clock_ms();
    if(!controls_visible){controls_visible=true;if(fullscreen)native_call(233,window,4);dirty=true;}
}
static void accept_resize(){
    if(!resize_pending)return;
    if(native_accept_resize(window,surface)){
        fullscreen=(int64_t)native_call(233,window,0)==1;resize_pending=false;
        seek_drag=volume_drag=false;hover=-1;show_controls();dirty=true;
    }
}
static void set_fullscreen(bool value){
    int64_t result=native_call(233,window,value?1:2);
    if(result<0)return;fullscreen=result==1;resize_pending=true;accept_resize();show_controls();dirty=true;
}
static int hit_control(const NativeEvent&e){
    VideoLayout l(surface.w,surface.h,fullscreen);
    if(!fullscreen&&l.open.hit(e.x,e.y))return 0;
    if((!media&&!display_width)||has_error){if(l.empty_open.hit(e.x,e.y))return 0;}
    if(!fullscreen||controls_visible){
        const VideoRect targets[]={l.play,l.stop,l.back,l.forward,l.mute,l.volume,l.full,l.seek};
        for(int i=0;i<8;++i)if(targets[i].hit(e.x,e.y))return i+1;
    }
    return -1;
}
static void pointer_seek(int x){
    if(!media||duration<=0)return;auto r=VideoLayout(surface.w,surface.h,fullscreen).seek;
    int at=x-r.x;if(at<0)at=0;if(at>r.w)at=r.w;seek_click=(int64_t)at*duration/r.w;
}
static void pointer_volume(int x){
    auto r=VideoLayout(surface.w,surface.h,fullscreen).volume;int v=(x-r.x)*100/r.w;
    volume=v<0?0:v>100?100:v;if(stream)NativeAudio::control(NativeAudio::StreamVolume,volume,muted);dirty=true;
}
static void poll(){
    NativeEvent e{};for(unsigned i=0;i<64&&native_call(205,window,(uint64_t)&e);++i){
        if(e.type==7){exiting=true;continue;}
        if(e.type==8){resize_pending=true;continue;}
        if(e.type==3||e.type==1||e.type==4||e.type==5)show_controls();
        if(picker.window)continue;
        if(e.type==1)keyboard_control=-1;
        if(e.type==5){
            if(e.key==9&&!(e.mods&5)){
                const int order[]={0,2,3,1,4,5,6,7};
                int at=-1;for(int j=0;j<8;++j)if(order[j]==keyboard_control)at=j;
                bool reverse=e.mods&2;if(at<0&&reverse)at=0;
                do{
                    at=(at+(reverse?7:1))%8;keyboard_control=order[at];
                }while((fullscreen&&!keyboard_control)||(!media&&(keyboard_control==2||keyboard_control==3||keyboard_control==4)));
                dirty=true;continue;
            }
            if(e.key==27&&keyboard_control>=0){keyboard_control=-1;dirty=true;if(!fullscreen)continue;}
            if(e.key==0x1041||e.key==0x1042||(keyboard_control==6&&(e.key==0x1043||e.key==0x1044))){
                int v=(int)volume+((e.key==0x1041||e.key==0x1043)?5:-5);volume=v<0?0:v>100?100:v;
                if(stream)NativeAudio::control(NativeAudio::StreamVolume,volume,muted);dirty=true;continue;
            }
            if(keyboard_control>=0&&(e.key==13||e.key==10||e.key==' ')){
                if(keyboard_control==6)keyboard_control=5;
            }else{
            if((e.mods&1)&&(e.key=='o'||e.key=='O'))want_open=true;
            else if(e.key==' ')want_pause=!want_pause;
            else if(e.key=='s'||e.key=='S')want_stop=true;
            else if(e.key==0x2050||e.key==0x1044)seek_delta-=5000;
            else if(e.key==0x204f||e.key==0x1043)seek_delta+=5000;
            else if(e.key=='f'||e.key=='F'||e.key==0x2044)want_fullscreen=!want_fullscreen;
            else if(e.key==27&&fullscreen){set_fullscreen(false);}
            else if(e.key=='m'||e.key=='M'){muted=!muted;if(stream)NativeAudio::control(NativeAudio::StreamVolume,volume,muted);dirty=true;}
            continue;
            }
        }
        if(e.type==4){int v=(int)volume+(e.delta>0?5:-5);volume=v<0?0:v>100?100:v;
            if(stream)NativeAudio::control(NativeAudio::StreamVolume,volume,muted);dirty=true;continue;}
        if(e.type==2){seek_drag=volume_drag=false;continue;}
        if(e.type==3){
            if(seek_drag&&e.key&1)pointer_seek(e.x);
            if(volume_drag&&e.key&1)pointer_volume(e.x);
            int next=hit_control(e);if(next!=hover){hover=next;dirty=true;}continue;
        }
        if(e.type!=5&&(e.type!=1||e.key!=1))continue;
        int target=e.type==5?keyboard_control:hit_control(e);
        switch(target){
            case 0:want_open=true;break;
            case 1:if((!media&&!path[0])||has_error)want_open=true;else want_pause=!want_pause;break;
            case 2:if(media)want_stop=true;break;
            case 3:if(media)seek_delta-=5000;break;
            case 4:if(media)seek_delta+=5000;break;
            case 5:muted=!muted;if(stream)NativeAudio::control(NativeAudio::StreamVolume,volume,muted);dirty=true;break;
            case 6:volume_drag=true;pointer_volume(e.x);break;
            case 7:want_fullscreen=!want_fullscreen;break;
            case 8:seek_drag=true;pointer_seek(e.x);break;
            default:{VideoLayout l(surface.w,surface.h,fullscreen);if(l.viewport.hit(e.x,e.y)){
                if(!media&&!path[0])want_open=true;
                else{uint64_t now=video_clock_ms();
                    if(last_click_at&&now-last_click_at<350&&e.x-last_click_x<6&&last_click_x-e.x<6&&e.y-last_click_y<6&&last_click_y-e.y<6){want_fullscreen=!want_fullscreen;last_click_at=0;}
                    else{last_click_at=now;last_click_x=e.x;last_click_y=e.y;}
                    want_pause=!want_pause;}
            }}break;
        }
    }
}
static void ui_tick(){
    accept_resize();
    bool visible=!fullscreen||!media||paused||ended||opening||seek_drag||volume_drag||hover>=0||video_clock_ms()-interaction_at<2400;
    if(visible!=controls_visible){controls_visible=visible;if(fullscreen)native_call(233,window,visible?4:3);dirty=true;}
}
static void time_label(int64_t ms,char*out){
    uint64_t sec=ms>0?ms/1000:0;
    if(sec>=3600)snprintf(out,24,"%llu:%02u:%02u",(unsigned long long)(sec/3600),(unsigned)(sec/60%60),(unsigned)(sec%60));
    else snprintf(out,24,"%02u:%02u",(unsigned)(sec/60),(unsigned)(sec%60));
}
static void fullscreen_icon(VideoRect r,uint32_t color){
    int x=r.x+(r.w-18)/2,y=r.y+(r.h-18)/2;
    for(int i=0;i<2;++i){int xx=x+i*12;surface.rect(xx,y,6,2,color);surface.rect(xx,y+16,6,2,color);}
    surface.rect(x,y,2,6,color);surface.rect(x+16,y,2,6,color);surface.rect(x,y+12,2,6,color);surface.rect(x+16,y+12,2,6,color);
}
static void icon_button(VideoRect r,NativeIcon icon,int id,bool enabled=true,bool primary=false){
    uint32_t bg=primary?0xffb19ae8:hover==id?0xff353242:0xff1c1d28;
    surface.rounded(r.x,r.y,r.w,r.h,primary?r.h/2:7,bg);
    native_draw_icon(surface,icon,r.x+(r.w-20)/2,r.y+(r.h-20)/2,20,!enabled?0xff5b5d70:primary?0xff191624:0xffeeeaf7);
}
static void render(){
    uint64_t begin=video_clock_ms();VideoLayout l(surface.w,surface.h,fullscreen);
    bool picture=display_width&&display_height&&!has_error&&!opening;
    bool accelerated=picture&&current_yuv&&gpu_picture(*current_yuv);
    VideoRect image=picture?video_fit(l.viewport,display_width,display_height):VideoRect{};
    if(accelerated){
        // The kernel snapshots only the bars and controls surrounding the video.
        surface.rect(0,0,surface.w,image.y,0xff080a10);
        surface.rect(0,image.y,image.x,image.h,0xff080a10);
        surface.rect(image.x+image.w,image.y,surface.w-image.x-image.w,image.h,0xff080a10);
        surface.rect(0,image.y+image.h,surface.w,surface.h-image.y-image.h,0xff080a10);
    }else{
        surface.rect(0,0,surface.w,surface.h,0xff080a10);
        if(picture){
            ensure_rgba();
            video_scale(surface.pixels,surface.w,image,displayed,display_width,display_height);
        }
    }
    const bool hint=fullscreen&&controls_visible&&begin-interaction_at<2400;
    VideoPresentControls controls{};
    // Chrome outside the image is already part of the window snapshot. Clear
    // only the intersecting patches to transparent before painting the UI.
    auto layer=[&](VideoRect r){
        int x=r.x>image.x?r.x:image.x,y=r.y>image.y?r.y:image.y;
        int right=r.x+r.w<image.x+image.w?r.x+r.w:image.x+image.w;
        int bottom=r.y+r.h<image.y+image.h?r.y+r.h:image.y+image.h;
        if(right<=x||bottom<=y)return;
        surface.rect(x,y,right-x,bottom-y,0);
        controls.regions[controls.count++]={(unsigned)x,(unsigned)y,(unsigned)(right-x),(unsigned)(bottom-y)};
    };
    if(accelerated){
        if(fullscreen&&controls_visible)layer(l.panel);
        if(hint)layer({surface.w/2-128,14,256,32});
        if(paused||ended||!media)layer({surface.w/2-30,l.viewport.y+l.viewport.h/2-30,60,60});
    }
    auto paint_controls=[&](){
        if(!fullscreen){
            surface.rect(0,0,surface.w,56,0xff171822);surface.rect(0,55,surface.w,1,0xff2a2938);
            const char*leaf=path;for(const char*p=path;*p;++p)if(*p=='/')leaf=p+1;
            surface.text(22,10,path[0]?leaf:"Video Player",0xfff1edf8,l.open.x-16,16);
            surface.text(22,33,opening?"Opening video":media?message:path[0]?"Ready to play":"Local video playback",0xff9e9aad,l.open.x-16,11);
            surface.rounded(l.open.x,l.open.y,l.open.w,l.open.h,6,hover==0?0xff484054:0xff302b3e);
            native_draw_icon(surface,NativeIcon::Open,l.open.x+10,l.open.y+8,16,0xffe5dbee);
            surface.text(l.open.x+34,l.open.y+9,"Open",0xfff0eafa,l.open.x+l.open.w-8,12);
        }
        if(!display_width||has_error||opening){
            int content_h=fullscreen?surface.h-132:l.viewport.h,cy=(fullscreen?0:l.viewport.y)+content_h/2;
            if(content_h>240){surface.rounded(surface.w/2-32,cy-94,64,64,16,0xff292438);native_draw_icon(surface,NativeIcon::Play,surface.w/2-15,cy-77,30,0xffc0a5f4);}
            const char*title=opening?"Opening video":has_error?"Could not open this video":"Open a video";
            surface.centered_text(16,cy-18,surface.w-32,26,title,0xfff0edf7,content_h>240?22:18);
            const char*detail=opening?"Preparing picture and sound...":has_error?message:"Choose an MP4 from your files.";
            surface.centered_text(20,cy+12,surface.w-40,22,detail,0xffa9a2ba,12);
            if(!opening){auto r=l.empty_open;surface.rounded(r.x,r.y,r.w,r.h,8,0xffb19ae8);
                surface.centered_text(r.x,r.y,r.w,r.h,"Browse files",0xff191624,13);
                if(content_h>280)surface.centered_text(0,r.y+49,surface.w,18,"Ctrl+O to browse your files",0xff777488,11);}
        }else if(paused||ended||!media){
            int x=surface.w/2-30,y=l.viewport.y+l.viewport.h/2-30;surface.rounded(x,y,60,60,30,0xff272334);
            native_draw_icon(surface,NativeIcon::Play,x+17,y+17,26,0xfff4eaff);
        }
        if(!fullscreen||controls_visible){
            auto p=l.panel;
            if(fullscreen)surface.rounded(p.x,p.y,p.w,p.h,10,0xff171923);else surface.rect(p.x,p.y,p.w,p.h,0xff171822);
            char now[24],total[24];time_label(position,now);time_label(duration,total);
            surface.text(p.x+24,p.y+8,now,0xffddd5eb,p.x+p.w/2,11);
            surface.text(p.x+p.w-24-ui_text_width(ui_font_for_pixels(11),total),p.y+8,total,0xff8f8a9f,p.x+p.w-20,11);
            auto s=l.seek;int track=s.y+7;surface.rect(s.x,track,s.w,4,0xff383545);
            int64_t pos=position<0?0:position>duration?duration:position;int progress=duration>0?pos*s.w/duration:0;
            surface.rect(s.x,track,progress,4,0xffba9ae9);
            if(media&&(hover==8||seek_drag))surface.rounded(s.x+progress-5,track-3,10,10,5,0xfff0e5ff);
            icon_button(l.stop,NativeIcon::Stop,2,media);icon_button(l.back,NativeIcon::Back,3,media);
            icon_button(l.play,media&&!paused&&!ended?NativeIcon::Pause:NativeIcon::Play,1,true,true);
            icon_button(l.forward,NativeIcon::Forward,4,media);
            // Speaker and app-volume control share the familiar system artwork.
            surface.rounded(l.mute.x,l.mute.y,l.mute.w,l.mute.h,7,hover==5?0xff353242:0xff1c1d28);
            for(int y=0;y<20;++y)for(int x=0;x<20;++x){unsigned coverage=volume_icon_coverage(volume,muted,x,y,20);
                int px=l.mute.x+5+x,py=l.mute.y+7+y;if(coverage&&px>=0&&py>=0&&px<surface.w&&py<surface.h)
                    surface.pixels[py*surface.w+px]=ui_font_blend(surface.pixels[py*surface.w+px],0xffddd4eb,coverage*255/16);}
            int vx=l.volume.x,vy=l.volume.y+9;surface.rect(vx,vy,l.volume.w,4,0xff454052);surface.rect(vx,vy,volume*l.volume.w/100,4,muted?0xff6a6479:0xffb9a0e6);
            surface.rounded(l.full.x,l.full.y,l.full.w,l.full.h,7,hover==7?0xff353242:0xff1c1d28);fullscreen_icon(l.full,0xffeee6fa);
            const char*hints[]={"Open video","Play / pause","Stop","Back 5 seconds","Forward 5 seconds","Mute","App volume","Fullscreen (F)","Seek"};
            if(hover>=0&&hover<9&&l.mute.x-(p.x+200)>110)surface.text(p.x+200,p.y+65,hints[hover],0xff91899f,l.mute.x-12,11);
            if(hint)surface.centered_text(0,18,surface.w,24,"Esc to leave fullscreen",0xffd4cadf,12);
        }
        if(keyboard_control>=0&&(!fullscreen||controls_visible)){
            const VideoRect strip[]={l.open,l.play,l.stop,l.back,l.forward,l.mute,l.volume,l.full};
            auto r=strip[keyboard_control];
            native_focus_ring(surface,r.x,r.y,r.w,r.h);
        }
    };
    paint_controls();
    if(accelerated){
        const auto& f=*current_yuv;
        VideoPresent req{(uintptr_t)f.pixels,(unsigned)f.w,(unsigned)f.h,
            1u+(f.bt709?1u:0u)+(f.full_range?2u:0u),(unsigned)image.x,(unsigned)image.y,
            (unsigned)image.w,(unsigned)image.h,(unsigned)surface.w,(unsigned)surface.h};
        VideoPresentSurface direct{req,f.token};
        direct.frame.pixels=0;
        controls.source=f.token?direct:VideoPresentSurface{req,0};
        int64_t rc=controls.count?native_call(235,window,(uintptr_t)&controls,sizeof(controls)):
                   f.token?native_call(235,window,(uintptr_t)&direct,sizeof(direct)):
                           native_call(235,window,(uintptr_t)&req,sizeof(req));
        if(!rc){++color_queued;if(controls.count)++overlay_queued;if(f.token)++direct_queued;dirty=false;}
        else if(rc==-2){
            ++color_busy;dirty=true;
            if(!color_retry_at)color_blocked_since=video_clock_ms();
            color_retry_at=video_clock_ms()+2;
        }
        else{
            color_error=(int)rc;gpu_color=false;ensure_rgba();
            video_scale(surface.pixels,surface.w,image,displayed,display_width,display_height);
            if(controls.count)paint_controls();
            accelerated=false;
        }
    }
    if(!accelerated||!dirty)color_retry_at=0;
    if(!accelerated)dirty=(int64_t)native_call(222,window,0)<0;
    uint64_t now_ms=video_clock_ms(),cost=now_ms-begin;if(cost>video_max_render_ms)video_max_render_ms=cost;
    render_clock=now_ms;
    if(!dirty&&started&&!paused&&published_pts!=video_last_pts){
        if(published_at&&now_ms-published_at>video_max_publish_gap_ms)video_max_publish_gap_ms=now_ms-published_at;
        published_at=now_ms;published_pts=video_last_pts;++video_frames_published;
    }
}
#endif
