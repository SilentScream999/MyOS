#include <cassert>
#include <initializer_list>
#include "src/gui/power_icons.h"
#include "src/gui/volume_popup.h"
#include "src/drivers/audio_volume.h"
int main(){
    for(auto screen:{320,640,1280,1920}){
        auto panel=volume_popup_layout(screen,screen*3/4,40,screen-100);
        assert(panel.x>=6&&panel.x+panel.w<=screen-6&&panel.y>=0);
        assert(panel.slider_right()>panel.slider_left());
        assert(panel.percent(panel.slider_left()-500)==0&&panel.percent(panel.slider_right()+500)==100);
        for(unsigned p=0;p<=100;++p){int actual=panel.percent(panel.thumb(p));assert(actual>=(int)p-1&&actual<=(int)p+1);}
    }
    unsigned loud=0,muted=0,quiet=0;
    for(int y=0;y<24;++y)for(int x=0;x<24;++x){
        auto a=volume_icon_coverage(80,false,x,y,24),b=volume_icon_coverage(80,true,x,y,24),c=volume_icon_coverage(10,false,x,y,24);
        assert(a<=16&&b<=16&&c<=16);loud+=a;muted+=b;quiet+=c;
    }
    assert(loud&&muted&&quiet&&loud!=muted&&loud>quiet);
    // Match the desktop's height-based taskbar policy, including minimum size.
    // The icon must grow at high resolutions and stay centered inside the tray.
    int previous=0;
    for(int height:{480,600,720,768,800,1080,1440,2160,4320}){
        int bar=height*60/1080;if(bar<30)bar=30;
        int size=volume_tray_icon_size(bar);
        assert(size>=previous&&size>=12&&size<=bar-14);
        if(bar>=40)assert(size*100>=bar*35&&size*100<=bar*39);
        int inset=(bar-10-size)/2;
        assert(inset>=2&&inset+size<=bar-12);
        previous=size;
    }
    assert(volume_tray_icon_size(60)==22);
    assert(volume_tray_icon_size(120)==44);
    for(int size:{12,16,18,20,22,29,44,88}){
        unsigned ink=0;
        unsigned quiet_ink=0,mute_ink=0;
        for(int y=0;y<size;++y)for(int x=0;x<size;++x){
            auto a=volume_icon_coverage(80,false,x,y,size);
            auto b=volume_icon_coverage(10,false,x,y,size);
            auto c=volume_icon_coverage(80,true,x,y,size);
            assert(a<=16&&b<=16&&c<=16);ink+=a;quiet_ink+=b;mute_ink+=c;
        }
        assert(ink>0);
        assert(ink>quiet_ink&&quiet_ink>0&&mute_ink>0);
    }
    AudioMixer mixer{};
    mixer.percent(200);assert(mixer.value.percent==100&&mixer.revision==2);
    mixer.percent(100);assert(mixer.revision==2);
    mixer.mute(2);assert(mixer.value.muted);
    mixer.key(0x2e);assert(!mixer.value.muted&&mixer.value.percent==90);
}
