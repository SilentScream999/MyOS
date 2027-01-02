// Settings presentation. Drawing and hit testing share this layout; image
// preparation remains in the app's bounded work loop.
struct SettingsLayout {
    int side,left,width;
    NativeDialogRect preview,image,placement,actions,status,volume,mute;
    static SettingsLayout current(){
        int side=176,left=side+28,width=surface.w-left-28;
        return {side,left,width,{left,112,width,surface.h-428},
            {left,surface.h-296,width,66},{left,surface.h-216,width,88},
            {left,surface.h-108,width,36},{left,surface.h-52,width,48},
            {left,112,width,180},{left,308,width,88}};
    }
    NativeDialogRect navigation(SettingsPage page)const{
        int y=page==WALLPAPER_PAGE?122:page==START_PAGE?168:page==NETWORK_PAGE?310:page==ABOUT_PAGE?356:264;
        return {12,y,side-24,42};
    }
    NativeDialogRect start_choice(unsigned style)const{
        constexpr int gap=12;
        int available=width-(START_STYLE_COUNT-1)*gap;
        int x=available*(int)style/START_STYLE_COUNT;
        int end=available*((int)style+1)/START_STYLE_COUNT;
        return {left+x+(int)style*gap,150,end-x,133};
    }
    NativeDialogRect bar_choice(unsigned style)const{
        int w=(width-12)/2;
        return {left+(int)style*(w+12),348,w,120};
    }
    NativeDialogRect mode(unsigned m)const{
        int gap=4,w=(placement.w-36-3*gap)/4;
        return {placement.x+18+(int)m*(w+gap),placement.y+40,w,32};
    }
    NativeDialogRect choose()const{return {image.x+image.w-140,image.y+17,122,32};}
    NativeDialogRect apply()const{return {actions.x+actions.w-160,actions.y,160,36};}
    NativeDialogRect cancel()const{return {actions.x+actions.w-268,actions.y+2,96,32};}
    NativeDialogRect reset()const{return {actions.x,actions.y+2,154,32};}
    NativeDialogRect lower()const{return {volume.x+volume.w-100,volume.y+126,32,30};}
    NativeDialogRect raise()const{return {volume.x+volume.w-60,volume.y+126,32,30};}
    NativeDialogRect mute_button()const{return {mute.x+mute.w-126,mute.y+28,108,32};}
    NativeDialogRect slider()const{return {volume.x+24,volume.y+86,volume.w-48,24};}
};
static int hovered=-1;static bool volume_drag=false;
static void settings_card(NativeDialogRect r){
    surface.rounded(r.x,r.y,r.w,r.h,8,0xff373344);
    surface.rounded(r.x+1,r.y+1,r.w-2,r.h-2,7,panel);
}
static void settings_button(NativeDialogRect r,const char* label,bool enabled=true,bool primary=false,bool selected=false,bool hover=false){
    uint32_t edge=selected?0xffa58bd4:0xff4a435b;
    uint32_t fill=primary?(hover?0xffc7b2f0:0xffb69adf):selected?0xff48385f:hover?0xff433a53:0xff352e43;
    if(!enabled){edge=0xff373140;fill=0xff302a3a;}
    surface.rounded(r.x,r.y,r.w,r.h,5,edge);surface.rounded(r.x+1,r.y+1,r.w-2,r.h-2,4,fill);
    surface.centered_text(r.x,r.y,r.w,r.h,label,!enabled?0xff837a92:primary?0xff21182f:ink,12);
}
#include "settings_network_view.h"
#include "settings_about_view.h"

static void settings_start_preview(NativeDialogRect r,StartButtonStyle style){
    constexpr int button_h=32;
    bool compact=style==START_ICON_ONLY;
    int w=compact?button_h:98;
    int x=r.x+6,y=r.y+r.h-button_h-5;
    surface.rounded(r.x,r.y,r.w,r.h,5,0xff171c31);
    surface.rect(r.x+1,y-5,r.w-2,1,0xff5a6490);
    surface.rect(r.x+1,y-4,r.w-2,button_h+8,0xff20243c);

    auto colors=start_button_colors(style);
    if(compact){
        surface.rounded(x,y,w,button_h,6,colors.top);
    }else{
        surface.rect(x,y,w,button_h,colors.edge);
        for(int row=1;row<button_h-1;++row)
            surface.rect(x+1,y+row,w-2,1,ui_font_blend(colors.top,colors.bottom,row*255/(button_h-1)));
        surface.rect(x,y+button_h-1,w,1,0xff101828);
    }
    const UiFont* font=ui_font_for_pixels(14);
    auto c=start_button_content(style,w,button_h,ui_text_width(font,"START"),font->height,7);
    surface.wizard(x+c.logo_x,y+c.logo_y,c.logo_size);
    if(!compact)surface.text(x+c.label_x,y+c.label_y,"START",colors.ink,x+w-4,14);
}

static void settings_draw_start(const SettingsLayout& layout){
    surface.text(layout.left,111,"Start button style",ink,surface.w-28,18);
    const char* titles[]={"Blue + START","Muted + START","Icon only"};
    const char* details[]={"Classic blue","Subtle navy","Compact taskbar button"};
    for(unsigned i=0;i<START_STYLE_COUNT;++i){
        auto r=layout.start_choice(i);
        bool selected=start_style==(int)i;
        bool hover=hovered==15+(int)i;
        uint32_t edge=selected?0xffaf98df:hover?0xff655a79:0xff41394f;
        uint32_t fill=selected?0xff332a44:hover?0xff30283c:panel;
        surface.rounded(r.x,r.y,r.w,r.h,8,edge);
        surface.rounded(r.x+1,r.y+1,r.w-2,r.h-2,7,fill);
        settings_start_preview({r.x+10,r.y+10,r.w-20,60},(StartButtonStyle)i);
        int radio_x=r.x+12,radio_y=r.y+83;
        surface.rounded(radio_x,radio_y,15,15,7,selected?0xffc6aff2:0xff7e718f);
        surface.rounded(radio_x+1,radio_y+1,13,13,6,fill);
        if(selected)surface.rounded(radio_x+4,radio_y+4,7,7,3,0xffdac7ff);
        surface.text(r.x+35,r.y+81,titles[i],ink,r.x+r.w-8,14);
        surface.text(r.x+12,r.y+107,details[i],muted,r.x+r.w-8,12);
    }
    surface.text(layout.left,309,"Taskbar style",ink,surface.w-28,18);
    for(int i=0;i<TASKBAR_STYLE_COUNT;++i){
        auto r=layout.bar_choice(i);
        bool soft=i==TASKBAR_SOFT,on=taskbar_style==i;
        uint32_t fill=on?0xff332a44:hovered==70+i?0xff30283c:panel;
        surface.rounded(r.x,r.y,r.w,r.h,8,on?0xffaf98df:hovered==70+i?0xff655a79:0xff41394f);
        surface.rounded(r.x+1,r.y+1,r.w-2,r.h-2,7,fill);
        int x=r.x+12,y=r.y+16,w=r.w-24;
        surface.rect(x,y,w,48,soft?0xff1b202f:0xff1d213a);
        surface.rect(x,y,w,1,soft?0xff414c63:0xff5a6490);
        for(int j=0;j<4;++j){
            int left=x+6+j*(w-8)/4,width=(w-8)/4-4;
            bool active=j==1;
            if(soft)surface.rounded(left,y+7,width,34,6,active?0xff394564:0xff272f43);
            else{
                surface.rect(left,y+7,width,34,active?0xff5568b0:0xff394165);
                surface.rect(left+1,y+8,width-2,32,active?0xff354378:0xff21263b);
                surface.rect(left+1,y+25,width-2,15,active?0xff28366a:0xff181c30);
            }
            if(active)surface.rect(left+(soft?width/4:1),y+(soft?39:7),soft?width/2:width-2,2,soft?0xffc2afff:0xff6688ff);
            int cx=left+width/2;
            if(!j)surface.wizard(cx-10,y+14,20);
            else if(j==3)surface.centered_text(left,y+7,width,34,"12:00",ink,12);
            else native_draw_icon(surface,j==1?NativeIcon::Open:NativeIcon::NewFile,cx-9,y+15,18,ink);
        }
        surface.rounded(x,r.y+81,15,15,7,on?0xffc6aff2:0xff7e718f);
        surface.rounded(x+1,r.y+82,13,13,6,fill);
        if(on)surface.rounded(x+4,r.y+85,7,7,3,0xffdac7ff);
        surface.text(x+23,r.y+79,soft?"Soft":"Classic",ink,r.x+r.w-8,14);
    }
    bool failed=taskbar_save_failed||start_save_failed;
    const char* status=taskbar_save_failed?"Could not save the taskbar style.":start_save_failed?"Could not save the Start button style.":
        taskbar_style<0||start_style<0?"Some styles are unavailable.":
        "Tab switches groups. Left and Right apply styles. Esc for categories.";
    surface.text(layout.left,489,status,failed?0xfff2b9b9:muted,surface.w-28,14);
}

static int settings_side=-1,settings_control=-1;
static constexpr SettingsPage side_order[]={WALLPAPER_PAGE,START_PAGE,SOUND_PAGE,NETWORK_PAGE,ABOUT_PAGE};
static int current_side(){
    for(int i=0;i<5;++i)if(page==side_order[i])return i;
    return 0;
}
static void settings_page(SettingsPage next){
    settings_side=settings_control=-1;
    page=next;volume_drag=false;hovered=-1;dirty=true;
    if(page==WALLPAPER_PAGE&&!picture.pixels&&job==IDLE&&native_image_file(candidate.path))begin_load(candidate.path);
    if(page==ABOUT_PAGE){about_force=true;about_note[0]=0;about_focus=-1;}
    if(page==START_PAGE||page==NETWORK_PAGE||page==ABOUT_PAGE)refresh();
}
static int settings_hit(int x,int y){
    auto l=SettingsLayout::current();
    if(l.navigation(WALLPAPER_PAGE).contains(x,y))return 0;
    if(l.navigation(SOUND_PAGE).contains(x,y))return 1;
    if(l.navigation(START_PAGE).contains(x,y))return 14;
    if(l.navigation(NETWORK_PAGE).contains(x,y))return 18;
    if(l.navigation(ABOUT_PAGE).contains(x,y))return 59;
    if(page==ABOUT_PAGE)return about_hit(l,x,y);
    if(page==NETWORK_PAGE){int id=settings_network_hit(x,y);return id<0?-1:id==13?19:id==14?20:id<5?30+id:id+16;}
    if(page==WALLPAPER_PAGE){
        if(job==IDLE){
            if(l.reset().contains(x,y))return 13;
            if(l.choose().contains(x,y))return 2;
            if(picture.pixels&&l.apply().contains(x,y))return 3;
            for(unsigned m=0;m<4;++m)if(l.mode(m).contains(x,y))return 4+m;
        }else if(job!=COMMITTING&&l.cancel().contains(x,y))return 8;
    }else if(page==START_PAGE){
        for(int i=0;taskbar_style>=0&&i<TASKBAR_STYLE_COUNT;++i)
            if(l.bar_choice(i).contains(x,y))return 70+i;
        for(unsigned i=0;start_style>=0&&i<START_STYLE_COUNT;++i)
            if(l.start_choice(i).contains(x,y))return 15+i;
    }else if(mixer>=0){
        if(l.lower().contains(x,y)&&(mixer&255)>0)return 9;
        if(l.raise().contains(x,y)&&(mixer&255)<100)return 10;
        if(l.mute_button().contains(x,y))return 11;
        if(l.slider().contains(x,y))return 12;
    }
    return -1;
}
// Hit-test the same layout used for pointer input so unavailable actions
// (busy, missing hardware, volume endpoints) drop out of the tab order.
struct SettingsControls {
    NativeDialogRect items[12];
    int count=0;
    SettingsControls(){
        auto l=SettingsLayout::current();
        auto add=[&](NativeDialogRect r){
            if(settings_hit(r.x+r.w/2,r.y+r.h/2)>=0)items[count++]=r;
        };
        if(page==WALLPAPER_PAGE){
            if(job!=IDLE)add(l.cancel());
            else{
                add(l.choose());for(int i=0;i<4;++i)add(l.mode(i));
                add(l.reset());add(l.apply());
            }
        }else if(page==SOUND_PAGE){add(l.slider());add(l.lower());add(l.raise());add(l.mute_button());}
    }
};
void preview_work(){
    if(!preview_pending||page!=WALLPAPER_PAGE)return;
    auto l=SettingsLayout::current();int pw=l.preview.w-28,ph=l.preview.h-28;
    if(pw>600)pw=600;if(ph>300)ph=300;
    if(desktop.width&&desktop.height){if((uint64_t)pw*desktop.height<(uint64_t)ph*desktop.width)ph=(uint64_t)pw*desktop.height/desktop.width;else pw=(uint64_t)ph*desktop.width/desktop.height;}
    preview_w=pw;preview_h=ph;
    auto r=wallpaper_layout(picture.width,picture.height,desktop.width,desktop.height,candidate.mode);
    int end=preview_row+4;if(end>ph)end=ph;
    for(int y=preview_row;y<end;++y)for(int x=0;x<pw;++x)
        preview_pixels[y*pw+x]=wallpaper_pixel(picture.pixels,picture.width,picture.height,r,(uint64_t)x*desktop.width/pw,(uint64_t)y*desktop.height/ph);
    preview_row=end;if(end==ph){preview_pending=false;dirty=true;}
}
void draw(){
    auto l=SettingsLayout::current();surface.rect(0,0,surface.w,surface.h,background);
    surface.rect(0,0,l.side,surface.h,0xff211e2d);surface.rect(l.side-1,0,1,surface.h,0xff363041);
    surface.text(22,28,"Settings",ink,l.side-12,24);
    surface.text(22,100,"PERSONALIZATION",0xff93879f,l.side-10,10);
    surface.text(22,242,"SYSTEM",0xff93879f,l.side-10,10);
    const char* page_names[]={"Wallpaper","Sound","Taskbar","Network","AboutOS"};
    const int page_hits[]={0,1,14,18,59};
    for(unsigned i=0;i<5;++i){bool selected=page==(SettingsPage)i;auto r=l.navigation((SettingsPage)i);
        if(selected||hovered==page_hits[i])surface.rounded(r.x,r.y,r.w,r.h,5,selected?0xff40334f:0xff302a3d);
        if(selected)surface.rounded(r.x,r.y+11,3,r.h-22,1,0xffc8a5ee);
        if(i==START_PAGE)surface.wizard(r.x+13,r.y+12,18);
        else native_draw_icon(surface,i==WALLPAPER_PAGE?NativeIcon::Fit:i==NETWORK_PAGE?NativeIcon::Network:i==ABOUT_PAGE?NativeIcon::Properties:NativeIcon::Music,r.x+13,r.y+12,18,selected?0xffddc6f6:muted);
        surface.text(r.x+42,r.y+13,page_names[i],selected?ink:muted,r.x+r.w-8,14);
    }
    surface.text(22,surface.h-44,"WyzarOS",muted,l.side-12,12);
    surface.text(l.left,24,page_names[page],ink,surface.w-28,28);
    const char* descriptions[]={"Choose the backdrop for your desktop.","Manage your system's audio output.","Choose a Start button and a taskbar style.","Manage Ethernet, Wi-Fi, and connection checks.","Get to know your OS and hardware."};
    surface.text(l.left,65,descriptions[page],muted,surface.w-28,14);
    if(page==WALLPAPER_PAGE){
        settings_card(l.preview);
        int px=l.preview.x+(l.preview.w-preview_w)/2,py=l.preview.y+(l.preview.h-preview_h)/2;
        if(picture.pixels&&!preview_pending){
            surface.rect(px-1,py-1,preview_w+2,preview_h+2,0xff54495f);
            for(int y=0;y<preview_h;++y)memcpy(surface.pixels+(py+y)*surface.w+px,preview_pixels+y*preview_w,preview_w*4);
        }else{
            int cx=l.preview.x+l.preview.w/2,cy=l.preview.y+l.preview.h/2;
            native_draw_icon(surface,NativeIcon::Fit,cx-14,cy-38,28,0xffb49bca);
            surface.centered_text(l.preview.x,cy+4,l.preview.w,22,picture.pixels?"Preparing preview...":"Your desktop, your style",ink,14);
            surface.centered_text(l.preview.x,cy+28,l.preview.w,20,"Choose an image to get started",muted,12);
        }
        settings_card(l.image);
        const char* path=candidate.path[0]?candidate.path:desktop.wallpaper.path;
        bool bundled=NativeFileDialog::equal(path,"/share/wall.raw");
        const char* name=path;for(const char* p=path;*p;++p)if(*p=='/')name=p+1;
        surface.text(l.image.x+18,l.image.y+13,picture.pixels?(bundled?"Default wallpaper":name):"Wallpaper image",ink,l.choose().x-12,14);
        surface.text(l.image.x+18,l.image.y+38,picture.pixels?(bundled?"Included with WyzarOS":path):"Select a PNG or JPEG from your files",muted,l.choose().x-12,12);
        settings_button(l.choose(),"Choose image...",job==IDLE,false,false,hovered==2);
        settings_card(l.placement);surface.text(l.placement.x+18,l.placement.y+14,"Image placement",ink,0,14);
        const char* modes[]={"Fill","Fit","Stretch","Center"};
        for(unsigned m=0;m<4;++m)settings_button(l.mode(m),modes[m],job==IDLE,false,candidate.mode==m,hovered==4+(int)m);
        settings_button(l.reset(),"Reset to default",job==IDLE,false,false,hovered==13);
        settings_button(l.apply(),job==COMMITTING?"Applying...":"Apply wallpaper",job==IDLE&&picture.pixels,true,false,hovered==3);
        if(job!=IDLE&&job!=COMMITTING)settings_button(l.cancel(),"Cancel",true,false,false,hovered==8);
        native_dialog_wrap(message,l.status.w,&surface,l.status.x,l.status.y,0,2,muted);
    }else if(page==START_PAGE){
        settings_draw_start(l);
    }else if(page==NETWORK_PAGE){
        settings_draw_network();
    }else if(page==ABOUT_PAGE){
        settings_draw_about(l);
    }else{
        settings_card(l.volume);
        native_draw_icon(surface,NativeIcon::Music,l.volume.x+22,l.volume.y+22,24,0xffc9b0e5);
        surface.text(l.volume.x+60,l.volume.y+21,"Output volume",ink,0,18);
        surface.text(l.volume.x+60,l.volume.y+49,"Volume for all applications",muted,l.volume.x+l.volume.w-92,12);
        char value[24]="--";if(mixer>=0){native_number(mixer&255,value);unsigned n=native_length(value);value[n]='%';value[n+1]=0;}
        surface.text(l.volume.x+l.volume.w-76,l.volume.y+26,value,ink,0,20);
        auto track=l.slider();int filled=mixer>=0?(track.w-12)*(mixer&255)/100:0;
        surface.rounded(track.x+6,track.y+10,track.w-12,4,2,0xff51455e);
        if(filled)surface.rounded(track.x+6,track.y+10,filled,4,2,0xffbea1e2);
        surface.rounded(track.x+filled,track.y+5,12,14,5,mixer>=0?0xffe6d3fa:0xff73677f);
        surface.text(l.volume.x+24,l.volume.y+134,"Changes apply immediately",muted,l.lower().x-12,12);
        settings_button(l.lower(),"-",mixer>=0&&(mixer&255)>0,false,false,hovered==9);
        settings_button(l.raise(),"+",mixer>=0&&(mixer&255)<100,false,false,hovered==10);
        settings_card(l.mute);
        surface.text(l.mute.x+22,l.mute.y+20,"System sound",ink,0,14);
        surface.text(l.mute.x+22,l.mute.y+46,mixer<0?"Audio output unavailable":(mixer&256)?"Output is muted":"Output is on",muted,l.mute_button().x-12,12);
        settings_button(l.mute_button(),mixer>=0&&(mixer&256)?"Unmute":"Mute",mixer>=0,false,mixer>=0&&(mixer&256),hovered==11);
    }
    NativeDialogRect ring{};
    if(settings_side>=0)ring=l.navigation(side_order[settings_side]);
    else if(page==START_PAGE&&taskbar_focus&&taskbar_style>=0)ring=l.bar_choice(taskbar_style);
    else if(page==START_PAGE&&start_style>=0)ring=l.start_choice(start_style);
    else if(page==ABOUT_PAGE&&about_focus>=0)ring=about_button(l,about_focus);
    else if(settings_control>=0){
        SettingsControls controls;
        if(settings_control>=controls.count)settings_control=-1;
        else ring=controls.items[settings_control];
    }
    native_focus_ring(surface,ring.x,ring.y,ring.w,ring.h);
    dirty=(int64_t)native_call(222,window)<0;
}
static void slider_volume(int x){
    auto r=SettingsLayout::current().slider();int level=(x-r.x-6)*100/(r.w-12);
    if(level<0)level=0;if(level>100)level=100;
    if(mixer>=0&&(mixer&255)!=level){NativeAudio::control(NativeAudio::Volume,level);refresh();}
}
bool event(const NativeEvent& e){
    if(e.type==7)return false;
    if(e.type==8&&native_accept_resize(window,surface))prepare_preview();
    if(picker.window)return true;
    if(e.type==1)settings_side=settings_control=-1;
    if(e.type==5&&!(e.mods&5)){
        bool tab=e.key==9,arrow=e.key>=0x1041&&e.key<=0x1044;
        bool activate=e.key==13||e.key==10||e.key==' ';
        int step=(tab?(e.mods&2):e.key==0x1041||e.key==0x1044)?-1:1;
        bool network_busy=page==NETWORK_PAGE&&(network_settings.active||network_settings.wireless||network_settings.focus>=0);
        if(e.key==0x203f||(e.key==27&&job==IDLE&&!network_busy)){
            settings_side=current_side();settings_control=about_focus=-1;dirty=true;return true;
        }
        if(settings_side>=0){
            if(arrow||tab){settings_side=(settings_side+5+step)%5;dirty=true;return true;}
            if(activate){
                settings_page(side_order[settings_side]);
                if(page==NETWORK_PAGE)settings_network_key({5,0,0,9,0,0});
                else if(page==ABOUT_PAGE)about_focus=0;
                else if(page==START_PAGE)taskbar_focus=false;
                else if(SettingsControls().count)settings_control=0;
                else settings_side=current_side();
                return true;
            }
        }
        if(page==ABOUT_PAGE){
            if(tab||arrow){
                int next=about_focus<0?(step>0?0:2):about_focus+step;
                if(next<0||next>2){settings_side=current_side();about_focus=-1;}
                else about_focus=next;
                dirty=true;return true;
            }
            if(activate&&about_focus>=0){about_action(about_focus);return true;}
        }else if(page!=NETWORK_PAGE&&page!=START_PAGE){
            SettingsControls controls;
            if(settings_control>=controls.count)settings_control=-1;
            if(settings_control>=0){
                auto r=controls.items[settings_control];
                int x=r.x+r.w/2,y=r.y+r.h/2;
                if(settings_hit(x,y)==12&&(activate||e.key==0x1043||e.key==0x1044)){
                    if(activate)NativeAudio::control(NativeAudio::Mute,2);
                    else NativeAudio::control(NativeAudio::Volume,step<0?((mixer&255)<5?0:(mixer&255)-5):((mixer&255)>95?100:(mixer&255)+5));
                    refresh();dirty=true;return true;
                }
                if(activate){
                    int previous=settings_control;
                    event({1,x,y,1,0,0});settings_control=previous;dirty=true;return true;
                }
            }
            if(tab||(arrow&&settings_control>=0)){
                int next=settings_control<0?(step>0?0:controls.count-1):settings_control+step;
                if(next<0||next>=controls.count){settings_control=-1;settings_side=current_side();}
                else settings_control=next;
                dirty=true;return true;
            }
        }
    }
    if(e.type==5){
        if((e.mods&1)&&e.key=='1')settings_page(WALLPAPER_PAGE);
        if((e.mods&1)&&e.key=='2')settings_page(SOUND_PAGE);
        if((e.mods&1)&&e.key=='3')settings_page(START_PAGE);
        if((e.mods&1)&&e.key=='4')settings_page(NETWORK_PAGE);
        if((e.mods&1)&&e.key=='5')settings_page(ABOUT_PAGE);
        if(page==ABOUT_PAGE&&about_key(e))return true;
        if(page==NETWORK_PAGE&&settings_network_key(e))return true;
        if(page==START_PAGE&&e.key=='\t'){taskbar_focus=!taskbar_focus;dirty=true;}
        if(page==START_PAGE&&!e.mods&&(e.key==0x1044||e.key==0x1043)){
            int step=e.key==0x1044?-1:1;
            if(taskbar_focus&&taskbar_style>=0)select_taskbar_style((taskbar_style+step+TASKBAR_STYLE_COUNT)%TASKBAR_STYLE_COUNT);
            else if(!taskbar_focus&&start_style>=0)select_start_style((start_style+step+START_STYLE_COUNT)%START_STYLE_COUNT);
        }
        if(e.key==27&&job!=IDLE&&job!=COMMITTING){cancel();note("Cancelled. Current wallpaper was kept.");}
    }
    if(e.type==2)volume_drag=false;
    if(e.type==3){
        if(volume_drag)slider_volume(e.x);
        int next=settings_hit(e.x,e.y);if(next!=hovered){hovered=next;dirty=true;}
    }
    if(e.type==1&&e.key==1){
        int hit=settings_hit(e.x,e.y);
        if(page==NETWORK_PAGE&&hit!=0&&hit!=1&&hit!=14&&hit!=18&&hit!=59){settings_network_click(e.x,e.y,e.mods);return true;}
        if(hit==0)settings_page(WALLPAPER_PAGE);else if(hit==1)settings_page(SOUND_PAGE);
        else if(hit==14)settings_page(START_PAGE);
        else if(hit==18)settings_page(NETWORK_PAGE);
        else if(hit==59)settings_page(ABOUT_PAGE);
        else if(page==ABOUT_PAGE){if(hit>=60&&hit<63)about_action(hit-60);}
        else if(page==START_PAGE&&hit>=70&&hit<70+TASKBAR_STYLE_COUNT)select_taskbar_style(hit-70);
        else if(hit>=15&&hit<15+START_STYLE_COUNT)select_start_style(hit-15);
        else if(hit==2){if(!picker.show(false,candidate.path[0]?candidate.path:"/home/"))note("Could not open the image browser.");}
        else if(hit==3)apply();
        else if(hit>=4&&hit<=7){candidate.mode=hit-4;prepare_preview();}
        else if(hit==8){cancel();note("Cancelled. Current wallpaper was kept.");}
        else if(hit==9||hit==10){int level=(mixer&255)+(hit==9?-5:5);NativeAudio::control(NativeAudio::Volume,level<0?0:level>100?100:level);refresh();}
        else if(hit==11){NativeAudio::control(NativeAudio::Mute,2);refresh();}
        else if(hit==12){volume_drag=true;slider_volume(e.x);}
        else if(hit==13)begin_load("/share/wall.raw",true);
    }
    return true;
}
