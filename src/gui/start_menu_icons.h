#ifndef WYZAR_START_MENU_ICONS_H
#define WYZAR_START_MENU_ICONS_H

#include "power_icons.h"

// Match the footer icons' smooth, rounded strokes without relying on font glyphs.
static unsigned start_menu_chevron_coverage(bool next,int x,int y,int size) {
    if(size<=0)return 0;
    unsigned coverage=0;
    for(int sy=0;sy<4;++sy)for(int sx=0;sx<4;++sx) {
        int px=(x*8+sx*2+1)*24/size-96;
        int py=(y*8+sy*2+1)*24/size-96;
        if(!next)px=-px;
        if(power_icon_stroke(px,py,-28,-48,28,0)||
           power_icon_stroke(px,py,28,0,-28,48))++coverage;
    }
    return coverage;
}

#endif
