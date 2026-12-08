#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "src/drivers/battery.h"
#include "src/gui/battery_icon.h"
#include "src/drivers/battery_ec_wait.h"
using namespace battery;
int main(){
    for(uint64_t reply:{0ULL,20000ULL,3000000ULL,30000000ULL}){
        uint64_t now=0;unsigned spins=0,sleeps=0;
        bool ok=battery_ec_wait([&](){return now>=reply?1u:0u;},1,1,[&](){return now;},
            [&](){++spins;now+=1000;},[&](){++sleeps;now+=1000000;});
        assert(ok==(reply<20000000));assert(spins<=50);
        if(reply>50000)assert(sleeps>0);
        assert(now<=21000000);
    }
    // A 1-ms sleep can resume late during device startup. A ready reply must
    // still succeed; an unready controller must time out without another sleep.
    for(bool ready:{false,true}){
        uint64_t now=0;unsigned sleeps=0;
        bool ok=battery_ec_wait([&](){return ready&&now>=3000000?1u:0u;},1,1,[&](){return now;},
            [&](){now+=1000;},[&](){++sleeps;now+=30000000;});
        assert(ok==ready&&sleeps==1);
    }
    InfoCache cache{};
    assert(cache.due(0));cache.store(0,true,0,50000,12000);
    for(uint64_t now=5000;now<300000;now+=5000)assert(!cache.due(now));
    assert(cache.due(300000)&&cache.full==50000);
    cache.absent();assert(cache.due(300001)&&!cache.valid);
    cache.store(300001,false);assert(!cache.due(330000)&&cache.due(330001));
    cache.store(330001,true,0,unknown,12000);assert(!cache.valid&&cache.due(360001));
    assert(battery_symbol(true,true,true,true)==BatterySymbol::Charging);
    assert(battery_symbol(true,false,true,true)==BatterySymbol::Plugged);
    assert(battery_symbol(false,false,false,false)==BatterySymbol::None);
    for(int bar:{30,40,60,80,120,240}){
        auto size=battery_icon_size(bar);assert(size.h==(size.w*29+43)/44&&size.w<=bar-4&&size.h<=bar-10);
        if(bar>=60)assert(size.w<=bar*40/60); // Keep the approved size reduction.
        unsigned bolt=0,plug=0,difference=0;
        int body_top=size.h,body_bottom=-1;
        for(int y=0;y<size.h;++y)for(int x=0;x<size.w;++x){
            auto a=battery_icon_coverage(100,BatterySymbol::Charging,x,y,size.w,4);
            auto b=battery_icon_coverage(100,BatterySymbol::Plugged,x,y,size.w,1);
            auto plain=battery_icon_coverage(100,BatterySymbol::None,x,y,size.w,1);
            if(plain){if(y<body_top)body_top=y;if(y>body_bottom)body_bottom=y;}
            assert(a<=16&&b<=16);bolt+=a;plug+=b>plain;difference+=a!=b;
            for(int percent:{0,25,50,98,100}){
                auto fill=battery_icon_coverage(percent,BatterySymbol::None,x,y,size.w,2);
                auto charging=battery_icon_coverage(percent,BatterySymbol::Charging,x,y,size.w,2);
                auto plugged=battery_icon_coverage(percent,BatterySymbol::Plugged,x,y,size.w,2);
                assert(charging==plugged&&plugged<=fill);
                // Only the plug's small inset at the top-left can alter fill.
                if(x*44>=14*size.w||y*44>=14*size.w)assert(fill==plugged);
                for(int layer=0;layer<5;++layer)assert(battery_icon_coverage(percent,BatterySymbol::Charging,x,y,size.w,layer)<=16);
            }
        }
        assert(bolt&&plug&&difference);
        int tray_y=11,tray_h=bar-10,top=battery_icon_top(tray_y,tray_h,size.w);
        int centre_error=2*top+body_top+body_bottom+1-(2*tray_y+tray_h);
        assert(centre_error>=-2&&centre_error<=2); // Visible body within one pixel of tray centre.
        assert(top>=tray_y&&top+size.h<=tray_y+tray_h);
    }
    // The actual fill spans the full interior height, not a lower strip. The
    // plug head is low and its stem joins the outline at the left wall.
    for(int y=13;y<24;++y){
        assert(battery_icon_coverage(100,BatterySymbol::None,15,y,44,2)==16);
        assert(battery_icon_coverage(50,BatterySymbol::Plugged,15,y,44,2)==16);
        assert(battery_icon_coverage(50,BatterySymbol::Plugged,35,y,44,2)==0);
    }
    for(int y=13;y<25;++y)assert(battery_icon_coverage(50,BatterySymbol::Plugged,8,y,44,1)>0);
    assert(battery_icon_coverage(50,BatterySymbol::Plugged,5,9,44,1)>0);
    assert(battery_icon_coverage(50,BatterySymbol::Plugged,5,1,44,1)==0);
    assert(battery_icon_coverage(100,BatterySymbol::None,11,12,44,2)>0);
    assert(battery_icon_coverage(100,BatterySymbol::Plugged,11,12,44,2)==0); // Plug body cuts into the roof/fill.
    Pack packs[8]{};
    auto s=summarize(packs,8,false,false);assert(!s.detected&&s.percent==-1&&!s.status_known);
    packs[0]={true,true,true,0,50000,25000,10000,12000,1};
    s=summarize(packs,1,true,false);assert(s.percent==50&&s.minutes==150&&s.discharging&&!s.charging);
    packs[0].rate=0;packs[0].remaining=49000;
    s=summarize(packs,1,true,true);assert(s.percent==98&&!s.discharging&&!s.charging&&s.status_known&&s.minutes==-1);
    assert(status_text(s)[0]=='N'&&packs[0].state==1); // Keep firmware bits intact for diagnostics.
    s=summarize(packs,1,true,false);assert(s.discharging); // AC absent: preserve reported discharge.
    s=summarize(packs,1,false,false);assert(s.discharging);
    packs[0].rate=10000;s=summarize(packs,1,true,true);assert(s.discharging); // Real flow on AC remains visible.
    packs[0].rate=unknown;s=summarize(packs,1,true,true);assert(s.discharging);
    packs[0].state=2;packs[0].remaining=50000;packs[0].rate=0;
    s=summarize(packs,1,true,true);assert(!s.charging&&!s.discharging);
    packs[0]={true,true,true,0,50000,25000,10000,12000,1};
    packs[1]={true,true,true,1,5000,1000,1000,10000,1};
    s=summarize(packs,2,true,false);assert(s.percent==35&&s.minutes==105&&s.present==2);
    packs[1].present=false;s=summarize(packs,2,false,false);assert(s.percent==50&&s.present==1&&s.detected==2);
    packs[1].presence_known=false;s=summarize(packs,2,false,false);assert(s.percent==-1&&!s.status_known);
    packs[1].presence_known=true;packs[1].present=true;
    packs[1].remaining=unknown;s=summarize(packs,2,false,false);assert(s.percent==-1&&s.minutes==-1);
    packs[1].remaining=9000;s=summarize(packs,2,false,false);assert(s.percent==75); // Clamp over-full firmware readings.
    packs[1].state=3;s=summarize(packs,2,false,false);assert(!s.status_known&&s.minutes==-1);
    packs[1].state=2;s=summarize(packs,2,false,false);assert(s.charging&&s.discharging&&s.minutes==-1);
    packs[1].voltage=unknown;s=summarize(packs,2,false,false);assert(s.percent==-1);
    packs[1].voltage=0xfffffffe;s=summarize(packs,2,false,false);assert(s.percent==-1);
    packs[0].rate=unknown;s=summarize(packs,1,true,false);assert(s.percent==50&&s.minutes==-1);
    packs[0].full=0;s=summarize(packs,1,true,false);assert(s.percent==-1);
    packs[0].full=unknown;s=summarize(packs,1,true,false);assert(s.percent==-1);
    packs[0].full=0xfffffffe;packs[0].remaining=0xfffffffe;packs[0].voltage=1000000;packs[0].units=1;packs[0].rate=1;
    for(auto& p:packs)p=packs[0];s=summarize(packs,8,true,false);assert(s.percent==100&&s.minutes==-1);
    Warning w{};s={};s.present=1;s.status_known=true;s.discharging=true;s.percent=15;
    assert(w.update(s)==1&&w.update(s)==0);s.percent=5;assert(w.update(s)==2&&w.update(s)==0);
    s.ac_known=true;s.ac=true;assert(w.update(s)==0&&w.level==0);
    s.ac=false;s.percent=15;assert(w.update(s)==1);s.percent=20;assert(w.update(s)==0&&w.level==0);
    s.percent=-1;s.critical=true;assert(w.update(s)==2);
    s.status_known=false;w={};assert(w.update(s)==0);
    puts("PASS: capacity weighting/units, unknown/removed packs, overflow, estimates and warning hysteresis");
}
