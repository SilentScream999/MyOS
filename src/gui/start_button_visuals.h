#ifndef WYZAR_START_BUTTON_VISUALS_H
#define WYZAR_START_BUTTON_VISUALS_H

#include "desktop_protocol.h"

struct StartButtonColors {
    uint32_t top, bottom, edge, ink;
};

static constexpr StartButtonColors start_button_colors(StartButtonStyle style,bool open=false,bool hover=false) {
    if(style==START_BLUE)return {0xff4a7ad8,0xff2a50b0,0xff1a3a90,0xffffffff};
    if(style==START_ICON_ONLY){
        uint32_t color=open?0xff404f77:hover?0xff354260:0xff28324d;
        return {color,color,color,0xfff3f6ff};
    }
    if(open)return {0xff404f77,0xff303d5f,0xff7589b4,0xfff3f6ff};
    if(hover)return {0xff3a486c,0xff2d3957,0xff6677a1,0xfff3f6ff};
    return {0xff303b5b,0xff25304b,0xff4b5880,0xfff3f6ff};
}

struct StartButtonContent { int logo_x, logo_y, logo_size, label_x, label_y; };

static constexpr StartButtonContent start_button_content(StartButtonStyle style,int width,int height,
                                                         int label_width,int label_height,int shift) {
    bool compact=style==START_ICON_ONLY;
    int leading=(width-label_width)/2;
    int size=compact?height*3/4:height*2/3;
    if(size<16)size=16;
    if(size>32)size=32;
    if(!compact&&size>leading-8)size=leading-8;
    return {compact?(width-size)/2:(leading-size)/2+shift,(height-size)/2,size,
            leading+shift,(height-label_height)/2};
}

#endif
