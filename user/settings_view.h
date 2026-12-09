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
    NativeDialogRect navigation(bool wallpaper)const{return {12,wallpaper?122:218,side-24,42};}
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
static void settings_page(bool wallpaper){
    wallpaper_page=wallpaper;volume_drag=false;hovered=-1;dirty=true;
    if(wallpaper&&!picture.pixels&&job==IDLE&&native_image_file(candidate.path))begin_load(candidate.path);
}
static int settings_hit(int x,int y){
    auto l=SettingsLayout::current();
    if(l.navigation(true).contains(x,y))return 0;
    if(l.navigation(false).contains(x,y))return 1;
    if(wallpaper_page){
        if(job==IDLE){
            if(l.reset().contains(x,y))return 13;
            if(l.choose().contains(x,y))return 2;
            if(picture.pixels&&l.apply().contains(x,y))return 3;
            for(unsigned m=0;m<4;++m)if(l.mode(m).contains(x,y))return 4+m;
        }else if(job!=COMMITTING&&l.cancel().contains(x,y))return 8;
    }else if(mixer>=0){
        if(l.lower().contains(x,y)&&(mixer&255)>0)return 9;
        if(l.raise().contains(x,y)&&(mixer&255)<100)return 10;
        if(l.mute_button().contains(x,y))return 11;
        if(l.slider().contains(x,y))return 12;
    }
    return -1;
}
void preview_work(){
    if(!preview_pending||!wallpaper_page)return;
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
    surface.text(22,196,"SYSTEM",0xff93879f,l.side-10,10);
    for(unsigned i=0;i<2;++i){bool wallpaper=i==0,selected=wallpaper_page==wallpaper;auto r=l.navigation(wallpaper);
        if(selected||hovered==(int)i)surface.rounded(r.x,r.y,r.w,r.h,5,selected?0xff40334f:0xff302a3d);
        if(selected)surface.rounded(r.x,r.y+11,3,r.h-22,1,0xffc8a5ee);
        native_draw_icon(surface,wallpaper?NativeIcon::Fit:NativeIcon::Music,r.x+13,r.y+12,18,selected?0xffddc6f6:muted);
        surface.text(r.x+42,r.y+13,wallpaper?"Wallpaper":"Sound",selected?ink:muted,r.x+r.w-8,14);
    }
    surface.text(22,surface.h-44,"WyzarOS",muted,l.side-12,12);
    surface.text(l.left,24,wallpaper_page?"Wallpaper":"Sound",ink,surface.w-28,28);
    surface.text(l.left,65,wallpaper_page?"Choose the backdrop for your desktop.":"Manage your system's audio output.",muted,surface.w-28,14);
    if(wallpaper_page){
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
    if(e.type==5){
        if((e.mods&1)&&e.key=='1')settings_page(true);
        if((e.mods&1)&&e.key=='2')settings_page(false);
        if(e.key==27&&job!=IDLE&&job!=COMMITTING){cancel();note("Cancelled. Current wallpaper was kept.");}
    }
    if(e.type==2)volume_drag=false;
    if(e.type==3){
        if(volume_drag)slider_volume(e.x);
        int next=settings_hit(e.x,e.y);if(next!=hovered){hovered=next;dirty=true;}
    }
    if(e.type==1&&e.key==1){
        int hit=settings_hit(e.x,e.y);
        if(hit==0)settings_page(true);else if(hit==1)settings_page(false);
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
