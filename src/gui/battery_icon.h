#ifndef WYZAR_BATTERY_ICON_H
#define WYZAR_BATTERY_ICON_H
// Compact 44:29 artwork: a shallow battery body with full-height fill. The
// upright plug sinks into its top-left corner, with the wall forming the wire.
struct BatteryIconSize {int w,h;};
static BatteryIconSize battery_icon_size(int taskbar){
    int w=taskbar*40/60;if(w<20)w=20;
    if(w>taskbar-4)w=taskbar-4;
    return {w,(w*29+43)/44};
}
static int battery_icon_top(int tray_y,int tray_h,int width){
    // The visible body spans logical Y=10..27. Centre that body, rather than
    // the taller canvas reserved for the plug/bolt above its roof.
    return tray_y+(tray_h*44-width*37+44)/88;
}
enum class BatterySymbol { None, Charging, Plugged };
static BatterySymbol battery_symbol(bool known,bool charging,bool ac_known,bool ac){
    return known&&charging?BatterySymbol::Charging:ac_known&&ac?BatterySymbol::Plugged:BatterySymbol::None;
}
static bool battery_bolt(int x,int y){
    static constexpr int xs[]={27,20,25,23,32,27},ys[]={1,11,11,18,8,8};
    bool inside=false;
    for(int i=0,j=5;i<6;j=i++){
        int ax=xs[i]*8,ay=ys[i]*8,bx=xs[j]*8,by=ys[j]*8;
        if((ay>y)!=(by>y)){
            int cross=ax+(bx-ax)*(y-ay)/(by-ay);
            if(x<cross)inside=!inside;
        }
    }
    return inside;
}
static bool battery_round_rect(int x,int y,int left,int top,int right,int bottom,int radius){
    if(x<left||x>=right||y<top||y>=bottom)return false;
    int dx=x<left+radius?left+radius-x:x>right-radius?x-(right-radius):0;
    int dy=y<top+radius?top+radius-y:y>bottom-radius?y-(bottom-radius):0;
    return dx*dx+dy*dy<=radius*radius;
}
// Track, neutral outline/plug, charge fill, narrow bolt halo, green bolt.
// Compute all layers together so antialiasing doesn't repeat the geometry in
// the compositor. The fill remains continuous behind the bolt's thin outline.
struct BatteryIconCoverage {unsigned layer[5]{};};
static BatteryIconCoverage battery_icon_layers(int percent,BatterySymbol symbol,int x,int y,int width){
    BatteryIconCoverage result{};
    if(width<=0)return result;
    if(percent>100)percent=100;
    for(int sy=0;sy<4;++sy)for(int sx=0;sx<4;++sx){
        int px=(x*8+sx*2+1)*44/width,py=(y*8+sy*2+1)*44/width;
        bool body=battery_round_rect(px,py,64,80,320,216,20);
        bool inner=battery_round_rect(px,py,76,92,308,204,8);
        bool ink=(body&&!inner)||(px>=320&&px<344&&py>=112&&py<176);
        bool plug_cutout=false;
        if(symbol!=BatterySymbol::None){
            bool head=battery_round_rect(px,py,32,64,108,108,12);
            bool hollow=battery_round_rect(px,py,44,76,96,96,4);
            // Let the plug body overlap the roof and slightly inset the fill;
            // its narrow clearance keeps the outline legible even at 100%.
            plug_cutout=battery_round_rect(px,py,28,60,112,112,16);
            if(plug_cutout)ink=false;
            ink|=(head&&!hollow)||
                (((px>=44&&px<56)||(px>=84&&px<96))&&py>=40&&py<64)||
                (px>=64&&px<76&&py>=100&&py<128);
        }
        if(inner&&!plug_cutout)++result.layer[0];
        if(percent<0&&px>=192&&px<208&&py>=128&&py<160)ink=true;
        if(ink)++result.layer[1];
        if(inner&&!plug_cutout&&percent>=0&&px<76+232*percent/100)++result.layer[2];
        if(symbol==BatterySymbol::Charging&&px>=152&&px<=264&&py<=152){
            bool bolt=battery_bolt(px,py);
            bool halo=bolt||battery_bolt(px-6,py)||battery_bolt(px+6,py)||battery_bolt(px,py-6)||battery_bolt(px,py+6);
            if(halo)++result.layer[3];
            if(bolt)++result.layer[4];
        }
    }
    return result;
}
static unsigned battery_icon_coverage(int percent,BatterySymbol symbol,int x,int y,int width,int layer){
    return layer>=0&&layer<5?battery_icon_layers(percent,symbol,x,y,width).layer[layer]:0;
}
#endif
