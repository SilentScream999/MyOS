#ifndef WYZAR_POWER_ICONS_H
#define WYZAR_POWER_ICONS_H

// Geometric strokes in eighths of a logical pixel, sampled at 4x4 per pixel.
// Integer arithmetic keeps these small outline icons independent of FPU state.
static bool power_icon_stroke(int x,int y,int ax,int ay,int bx,int by) {
    int dx=bx-ax,dy=by-ay,px=x-ax,py=y-ay;
    int length=dx*dx+dy*dy,dot=px*dx+py*dy;
    const int radius=6;
    if(dot<=0)return px*px+py*py<=radius*radius;
    if(dot>=length){px=x-bx;py=y-by;return px*px+py*py<=radius*radius;}
    int cross=px*dy-py*dx;
    return (long long)cross*cross<=(long long)radius*radius*length;
}
static unsigned power_icon_coverage(bool shutdown,int x,int y,int size) {
    if(size<=0)return 0;
    unsigned coverage=0;
    for(int sy=0;sy<4;++sy)for(int sx=0;sx<4;++sx) {
        int px=(x*8+sx*2+1)*24/size-96;
        int py=(y*8+sy*2+1)*24/size-96;
        int distance=px*px+py*py;
        bool ring=distance>=50*50&&distance<=62*62;
        bool ink;
        if(shutdown) {
            ink=(ring&&!(py<-24&&px>-32&&px<32))||
                power_icon_stroke(px,py,0,-64,0,-8);
        } else {
            ink=(ring&&!(px>0&&py<0))||
                power_icon_stroke(px,py,0,-56,56,-56)||
                power_icon_stroke(px,py,32,-80,56,-56)||
                power_icon_stroke(px,py,56,-56,32,-32);
        }
        if(ink)++coverage;
    }
    return coverage;
}
static unsigned sleep_icon_coverage(int x,int y,int size){
    unsigned coverage=0;
    for(int sy=0;sy<4;++sy)for(int sx=0;sx<4;++sx){
        int px=(x*8+sx*2+1)*24/size-96, py=(y*8+sy*2+1)*24/size-96;
        int cut_x=px-30, cut_y=py+28;
        if(px*px+py*py<=67*67&&cut_x*cut_x+cut_y*cut_y>=58*58)++coverage;
    }
    return coverage;
}
static unsigned settings_icon_coverage(int x,int y,int size){
    unsigned coverage=0;
    for(int sy=0;sy<4;++sy)for(int sx=0;sx<4;++sx){
        int px=(x*8+sx*2+1)*24/size-96, py=(y*8+sy*2+1)*24/size-96;
        int ax=px<0?-px:px, ay=py<0?-py:py;
        int r2=ax*ax+ay*ay;
        bool tooth=ax<15||ay<15||(ax>32&&ay>32&&ax-ay<13&&ay-ax<13);
        if(r2>=28*28&&r2<=(tooth?76*76:58*58))++coverage;
    }
    return coverage;
}
#endif
