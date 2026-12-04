#include "native_ui.h"

extern "C" void _start(){
    constexpr int width=320,height=200;
    uint64_t win=native_call(200,(uint64_t)"Glass Test",240,180,width,height);
    auto* pixels=win?(uint32_t*)native_call(203,win):nullptr;
    if(!pixels||!native_window_alpha(win,WIN_ALPHA_GLASS)){
        native_call(60,1);for(;;){}
    }
    NativeSurface surface{pixels,width,height};
    surface.rect(0,0,width,height,0x241c2024);
    surface.rect(0,0,width,1,0x70687070);
    surface.rect(0,1,1,height-1,0x70687070);
    surface.rect(width-1,1,1,height-1,0x480c1014);
    surface.rect(1,height-1,width-2,1,0x480c1014);
    bool glass=true,published=false;
    for(;;){
        if(!published)published=(int64_t)native_call(222,win,0)>=0;
        NativeEvent event{};
        while(native_call(205,win,(uint64_t)&event)){
            if(event.type==7){native_call(60,0);for(;;){}}
            if(event.type==5&&event.key==' '&&native_window_alpha(win,
                glass?WIN_ALPHA_PREMULTIPLIED:WIN_ALPHA_GLASS))glass=!glass;
        }
        native_call(35,33);
    }
}
