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

static unsigned start_search_coverage(int x,int y,int size){
    if(size<=0)return 0;
    unsigned coverage=0;
    for(int sy=1;sy<8;sy+=2)for(int sx=1;sx<8;sx+=2){
        int u=((8*x+sx)*24+size/2)/size-80;
        int v=((8*y+sy)*24+size/2)/size-80;
        int d=u*u+v*v;
        if((d>=51*51&&d<=66*66)||power_icon_stroke(u,v,45,45,93,93))++coverage;
    }
    return coverage;
}

#endif
