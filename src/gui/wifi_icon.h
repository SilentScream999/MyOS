#pragma once

// Coverage from 0 to 64, using a 24 px design in quarter-pixel units.
struct WifiTrayIcon {
    bool off,disconnected;
    unsigned strength;

    WifiTrayIcon(bool disabled,bool connected,unsigned bars,unsigned phase)
        :off(disabled),disconnected(!disabled&&!connected&&!phase),
         strength(disabled?0:phase?phase-1:connected?bars:3){}

    unsigned coverage(int px,int py,int size)const{
        unsigned alpha=0;
        for(int j=0;j<4;++j)for(int i=0;i<4;++i){
            int dx=(px*8+i*2+1)*12/size-48,dy=76-(py*8+j*2+1)*12/size;
            int d=dx*dx+dy*dy,slash=dx+dy-28;
            if(disconnected){
                // Clear a small gap around the lower-right cross. The two
                // diagonal strokes have round caps to stay legible at 13 px.
                int u=dx-31,v=dy+1;
                if(u*u+v*v<=24*24){
                    int ax=u<0?-u:u,ay=v<0?-v:v;
                    int t=(ax+ay)/2;
                    if(t>10)t=10;
                    if((ax-t)*(ax-t)+(ay-t)*(ay-t)<=16)alpha+=4;
                    continue;
                }
            }
            if(off&&slash>=-10&&slash<=10){
                if(dx>=-34&&dx<=34&&slash>=-5&&slash<=5)alpha+=4;
                continue;
            }
            if(d<=49){alpha+=4;continue;}
            // Extend the fan from 90 to 106 degrees without clipping the tips.
            if(4*dy<3*(dx<0?-dx:dx))continue;
            unsigned arc=d>=16*16&&d<=24*24?1:d>=33*33&&d<=41*41?2:d>=50*50&&d<=58*58?3:0;
            if(arc)alpha+=arc<=strength?4:off?1:2;
        }
        return alpha;
    }
};

// Wired link. Four-by-four coverage matches the Wi-Fi icon at every scale.
struct EthernetTrayIcon {
    unsigned coverage(int px,int py,int size) const {
        unsigned alpha=0;
        for(int j=0;j<4;++j)for(int i=0;i<4;++i){
            int x=(px*8+i*2+1)*12/size,y=(py*8+j*2+1)*12/size;
            bool monitor=x>=5&&x<91&&y>=10&&y<66&&
                (x<13||x>=83||y<18||y>=58);
            bool cable=(x>=44&&x<52&&y>=66&&y<83)||
                (x>=13&&x<83&&y>=77&&y<85);
            if(monitor||cable)alpha+=4;
        }
        return alpha;
    }
};
