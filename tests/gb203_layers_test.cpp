#include <cassert>
#include <cstdio>
#include <array>
#include "src/drivers/gb203_damage.h"
#include "src/drivers/gb203_layers.h"
#include "src/gui/window_shadow.h"
#include "src/gui/start_menu_repair.h"
#include "src/gui/window_alpha.h"
#include "src/gui/alpha_renderer.h"

int main() {
    using nvidia::damage::Rainbow;
    nvidia::damage::ScaledRow scaled{};
    uint32_t source[320],out[2560];
    for(unsigned i=0;i<320;++i)source[i]=0x80000000u+i;
    for(unsigned width:{97u,320u,2011u,2560u}){
        assert(scaled.map(13,width-17,320,width));
        scaled.copy(out,source);
        out[10]=0xff123456; // resize grip must not contaminate the next row
        scaled.copy(out,source);
        for(unsigned x=0;x<width-17;++x)
            assert(out[x]==source[(2*(x+13)+1)*320/(2*width)]);
    }
    assert(!scaled.map(1,2560,320,2560) && !scaled.map(0,2561,320,3000));
    constexpr unsigned w=100,h=84,pitch=108;
    unsigned colors[720]{};
    Rainbow pane{0,0,w,h,0,0,colors};
    pane.tint={2,4,5,95,78,42};
    assert(pane.add_cover({4,0,95,78,1}));
    assert(pane.valid());
    // Every combination of crossing sides, with clipped captures and
    // a one-pixel change inside the procedural region on the next frame.
    {
        using namespace nvidia::damage;
        static uint32_t captured[h*stride],frozen[h*stride];
        Underlay backdrop{captured,frozen};
        Rainbow last{};
        for(unsigned mask=1;mask<16;++mask){
            auto a=pane;
            if(mask&1)a.top=22;
            if(mask&2)a.bottom=67;
            if(mask&4)a.left=15;
            if(mask&8)a.right=81;
            assert(a.valid() && a.crossing());
            uint32_t row[w]{};
            for(unsigned y=0;y<h;++y){
                for(unsigned x=0;x<w;++x)row[x]=mask*10000+y*w+x;
                backdrop.capture(a,row,0,32,y);
                backdrop.capture(a,row,32,w,y);
            }
            backdrop.publish(a,last);
            assert(backdrop.queued.mode);
            for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
                const bool needed=a.tint.contains(x,y) && !a.intersects(x,y,x+1,y+1);
                unsigned hits=0;
                for(auto& side:backdrop.sides)hits+=side.contains(x,y);
                assert(hits==unsigned(needed));
                if(needed)assert(frozen[y*stride+x]==mask*10000+y*w+x);
            }
            row[50]=0xdeadbeef;
            backdrop.capture(a,row,50,51,42);
            backdrop.publish(a,a);
            assert(!backdrop.queued.mode);
            last=a;
        }
    }
    auto no_tint=pane;
    no_tint.tint={};
    assert(pane.same_backing(no_tint) && !pane.same_client(no_tint));
    ++no_tint.bias;
    assert(!pane.same_backing(no_tint));
    StartMenuRepair repair{};
    assert(repair.plan(7,8,5,10,200,50,125,60,false));
    assert(repair.count==1 && repair.bands[0].top==300 && repair.bands[0].bottom==400);
    assert(repair.plan(5,14,5,10,200,50,125,60,true) && repair.count==3);
    for(int y=0;y<720;++y){
        unsigned hits=0;
        for(unsigned i=0;i<repair.count;++i)
            hits+=y>=repair.bands[i].top && y<repair.bands[i].bottom;
        assert(hits==unsigned((y>=125&&y<185)||(y>=200&&y<250)||(y>=650&&y<700)));
    }
    assert(repair.plan(-1,-1,5,10,200,50,125,60,true) && repair.count==1);
    assert(!repair.plan(7,-4,5,10,200,50,125,60,true));
    assert(!repair.plan(9,15,5,10,200,50,125,60,false));
    assert(!repair.plan(4,5,5,10,200,50,125,60,false));
    auto app=pane;
    assert(app.add_cover({34,20,72,50,1}));
    assert(app.same_client(pane) && !app.same_covers(pane));
    constexpr uint32_t fg=0x60201307, rgb=0x00123456, bg=0xffbbaa99;
    std::array<uint32_t,pitch*h> pixels;
    auto* bytes=(uint8_t*)pixels.data();
    {
        // Scaled GPU Test over Glass. Include a SIMD tail and leave the
        // row padding intact. The shader still sees the moving background.
        auto overlay=pane;
        const auto cover=app.covers[1];
        assert(!overlay.add_alpha_overlay(cover,25,true)); // two blurs
        assert(!overlay.add_alpha_overlay({2,20,72,50,1},25,false));
        assert(!no_tint.add_alpha_overlay(cover,25,false));
        assert(overlay.count==1 && overlay.add_alpha_overlay(cover,25,false));
        overlay.source[1].id=7;
        assert(overlay.has_alpha_overlay(7) && !overlay.has_alpha_overlay(42));
        assert(overlay.same_client(app) && !overlay.same_area(app));
        const uint32_t stripes[]={0,0x80401801u,0xff224466u};
        pixels.fill(fg);
        assert(alpha_render({pixels.data(),w,h,pitch*4,true},{stripes,3,1,12},
               {34,25,72,50},{0,0,w,h})==38*25);
        overlay.seal_opaque(bytes,pitch*4,0,0,w,h);
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<pitch;++x){
            uint32_t expected=fg;
            if(x>=34 && x<72 && y>=20 && y<50){
                if(y<25)expected|=0xff000000;
                else {
                    const auto src=stripes[(2*(x-34)+1)*3/76];
                    const auto a=src>>24;
                    const auto combined=a+((fg>>24)*(255-a)+127)/255;
                    expected=(window_source_over(src,fg)&0xffffffu)|(combined<<24);
                    for(auto base:{bg,0xff06123fu}){
                        const auto direct=window_source_over(src,window_source_over(fg,base));
                        const auto composed=window_source_over(pixels[y*pitch+x],base);
                        for(unsigned n=0;n<24;n+=8){
                            int diff=int((direct>>n)&255)-int((composed>>n)&255);
                            assert(diff>=-1 && diff<=1);
                        }
                    }
                }
            }
            assert(pixels[y*pitch+x]==expected);
        }
        assert(overlay.add_panel({42,30,62,40,0},0));
        overlay.seal_opaque(bytes,pitch*4,42,30,62,40);
        assert((pixels[33*pitch+50]>>24)==255 && pixels[33*pitch+41]==fg);
        puts("Transparent app over Glass, title, popup, scaling and moving backdrop passed");
    }
    auto paint=[&](const Rainbow& scene,int l,int t,int r,int b){
        for(int y=t;y<b;++y)for(int x=l;x<r;++x){
            auto& p=pixels[y*pitch+x];
            p=fg;
            for(unsigned i=1;i<scene.count;++i){
                auto c=scene.covers[i];
                if(x>=c.left&&x<c.right&&y>=c.top&&y<c.bottom)p=rgb+i;
            }
        }
        scene.seal_opaque(bytes,pitch*4,l,t,r,b);
    };
    // Start, overflow, group, volume, battery, Wi-Fi and clipboard.
    for(unsigned mode=0;mode<=6;++mode){
        pixels.fill(fg);
        paint(app,0,0,w,h);
        auto before=pixels;
        auto panel=app;
        assert(panel.add_panel({12,14,56,64,0},mode));
        assert(panel.menu==(mode==0) && panel.popup==mode);
        auto box=panel.covers[2];
        assert(panel.panel_only(mode,!mode,box,12,14,56,64));
        assert(!panel.panel_only(mode,!mode,box,12,14,57,64));
        assert(!panel.panel_only(mode,!mode,box,11,14,56,64));
        auto crossing=panel;
        crossing.left=10;
        assert(!crossing.panel_only(mode,!mode,box,15,18,44,50));
        --box.bottom;
        assert(!panel.panel_only(mode,!mode,box,15,18,44,50));
        assert(panel.valid() && panel.same_client(app) && !panel.same_area(app));
        paint(panel,12,14,56,64);
        assert(window_source_over(pixels[25*pitch+40],bg)==(0xff000000u|rgb)+2);
        assert(pixels[25*pitch+60]==(0xff000000u|rgb)+1);
        assert(pixels[25*pitch+11]==fg);
        auto moved=app;
        assert(moved.add_panel({20,9,63,64,0},mode));
        paint(moved,12,14,56,64);
        paint(moved,20,9,63,64);
        assert(pixels[25*pitch+15]==fg && pixels[11*pitch+55]==(0xff000000u|rgb)+2);
        paint(app,20,9,63,64);
        assert(pixels==before);
        paint(pane,34,20,72,50);
        for(auto p:pixels)assert(p==fg);
    }
    pane.left=60;
    assert(pane.crossing() && pane.over_tint(5,10,20,20) && !pane.intersects(5,10,20,20));
    assert(pane.add_cover({2,2,33,29,0}));
    pixels.fill(rgb);
    pane.seal_opaque(bytes,pitch*4,0,0,13,11);
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<pitch;++x)
        assert(pixels[y*pitch+x]==(x>=4&&x<13&&y>=5&&y<11?rgb|0xff000000u:rgb));
    while(pane.count<pane.limit)assert(pane.add_cover({5,10,20,20,1}));
    assert(!pane.add_panel({1,2,3,4,0},1) && !pane.popup && pane.valid());

    // Compare deferred shadows against black source-over in each channel,
    // including a repeated run, clipped edges and untouched row padding.
    VisibleRect outer{34,20,72,50};
    for(unsigned repeats:{1u,2u,5u}){
        pixels.fill(fg);
        window_shadow_draw({bytes,w,h,pitch*4,nullptr,{26,18,82,55}},outer,{0,0,w,h},nullptr,0,repeats);
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<pitch;++x){
            const unsigned a=window_shadow_alpha(outer,x,y);
            unsigned expected=fg;
            for(unsigned i=0;a&&i<repeats;++i){
                unsigned alpha=x>=26&&x<82&&y>=18&&y<55?
                    a+((expected>>24)*(255-a)+127)/255:255;
                expected=(alpha<<24)|(window_source_over(a<<24,expected)&0xffffffu);
            }
            assert(pixels[y*pitch+x]==expected);
        }
    }
    puts("12E.2 layered app, seven panel modes, movement, restoration and deferred shadows passed");
    {
        using namespace nvidia::damage;
        static unsigned live[h*width],frozen[h*width];
        LayerStore store{};
        store.planes[0]={live,frozen};
        auto scene=Rainbow{0,0,w,h,719,719,colors};
        scene.stack.active=true;
        scene.stack.count=1;
        scene.stack.panes[0]={2,3,2,98,83,71};
        assert(scene.add_cover({3,0,98,83,0}) && scene.valid());
        auto& p=scene.stack.panes[0];
        store.publish(scene.stack,{});
        assert(store.fuse_bottom(scene));
        unsigned row[w]{};
        auto edit=[&](unsigned x,unsigned y,unsigned pixel) {
            row[x]=pixel;
            store.capture(scene.stack,0,row,x,x+1,y);
            store.publish(scene.stack,scene.stack);
        };
        unsigned last_x=0,last_y=0;
        for (unsigned y:{2u,3u,6u,41u,78u,82u}) for (unsigned x:{3u,7u,31u,32u,94u,97u}) {
            if (last_x) edit(last_x,last_y,0);
            assert(store.fuse_bottom(scene));
            edit(x,y,0x70101010);
            last_x=x; last_y=y;
            const auto f=store.filter(scene);
            assert(f.saved && store.bottom_pixels==1);
            for (unsigned v=p.top;v<p.bottom;++v) for (unsigned u=p.left;u<p.right;++u) {
                const bool affected=u+4>=x && x+4>=u && v+4>=y && y+4>=v;
                assert(f.vertical.contains(u,v)==affected);
                if (affected) for (int d=-4;d<=4;++d)
                    assert(f.horizontal.contains(u,LayerSample::clamp(int(v)+d,p.top,p.bottom)));
            }
        }
        edit(3,82,0xff010203);
        edit(3,2,0xff010203);
        assert(store.bottom_pixels==3 && !store.filter(scene).saved);
        edit(97,82,0);
        assert(store.filter(scene).vertical.right==8);
        scene.left=4;
        assert(!store.filter(scene).saved && !store.fuse_bottom(scene));
        puts("15A clipped filter footprint, all client edges, shrinking foreground and crossing fallback passed");
    }
    {
        using namespace nvidia::damage;
        constexpr unsigned W=57,H=39;
        // The readback oracle visits a screen-clipped halo up to 32 rows
        // beyond the test rectangles before shrinking to the final sample.
        static uint32_t buffers[16][H*width],snapshot[height*stride];
        uint32_t full[H][W],temp[H][W];
        LayerStore store{};
        unsigned used=0;
        auto alloc=[&]{return buffers[used++];};
        assert(!store.reserve(1,alloc));
        store.enabled=true;
        assert(!store.reserve(9,alloc) && store.reserve(8,alloc) && used==16);
        Rainbow a{6,4,49,33,78,51,colors};
        for (unsigned i=0;i<720;++i) colors[i]=0xff000000u|(i*379983u&0xffffffu);
        a.stack.active=true;
        for(unsigned i=0;i<8;++i){
            const unsigned l=(i*11)%17,t=(i*5)%13,r=W-i%7,b=H-i%5;
            a.stack.panes[i]={2,l,t,r,b,int(i+1)};
            ++a.stack.count;
            assert(a.add_cover({int(l),int(t),int(r),int(b),1}));
        }
        assert(a.valid());
        auto bad=a;
        bad.stack.panes[2].id=1;
        assert(!bad.valid());
        bad=a;bad.stack.panes[7].bottom=height+1;
        assert(!bad.valid());
        // Independent full-image computation. Each pass blends the next
        // foreground and clamps its horizontal and vertical filters locally.
        for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x){
            const bool moving=a.intersects(x,y,x+1,y+1);
            snapshot[y*stride+x]=moving?0x40102305u:0xff012345u+x*97+y*125;
            full[y][x]=window_source_over(snapshot[y*stride+x],colors[(x+129)%720]);
        }
        for(unsigned i=0;i<8;++i){
            const auto p=a.stack.panes[i];
            for(unsigned y=0;y<H;++y)store.capture(a.stack,i,snapshot+y*stride,0,W,y);
            for(unsigned axis=0;axis<2;++axis)
                for(unsigned y=p.top;y<p.bottom;++y)for(unsigned x=p.left;x<p.right;++x){
                    unsigned sum[3]{};
                    for(int d=-4;d<=4;++d){
                        int u=x,v=y;
                        if(axis)v+=d;else u+=d;
                        if(u<int(p.left))u=p.left;
                        if(u>=int(p.right))u=p.right-1;
                        if(v<int(p.top))v=p.top;
                        if(v>=int(p.bottom))v=p.bottom-1;
                        auto c=axis?temp[v][u]:full[v][u];
                        for(unsigned k=0;k<3;++k)sum[k]+=(c>>(8*k))&255;
                    }
                    auto rgb=0xff000000u|(sum[2]/9)<<16|(sum[1]/9)<<8|sum[0]/9;
                    if(!axis)temp[y][x]=rgb;
                    else {
                        auto fg=0x30010101u+((x*17+y+i)%43)*0x10101;
                        snapshot[y*stride+x]=fg;
                        full[y][x]=window_source_over(fg,rgb);
                    }
                }
        }
        store.publish(a.stack,{});
        for(unsigned y=0;y<H;y+=3)for(unsigned x=0;x<W;x+=4)
            assert(layer_sample.sample(a,snapshot,x,y,store)==full[y][x]);
        const auto saved=store.planes[0].frozen[0];
        store.capture(a.stack,0,snapshot,0,1,0);
        assert(store.planes[0].frozen[0]==saved);
        store.publish(a.stack,a.stack);
        assert(store.planes[0].queued.right==1 && store.planes[0].queued.bottom==1);
        store.publish(a.stack,a.stack);
        assert(!store.planes[0].queued.mode);
        // Leave the last slot unused on the app desktop. Reject a
        // procedural source or an eighth app split.
        auto scene=a;
        scene.stack.apps=true;
        assert(!scene.stack.valid());
        --scene.stack.count;
        scene.stack.panes[0].mode=1;
        assert(scene.stack.valid() && !scene.valid());
        Rainbow apps{};
        apps.stack=scene.stack;
        assert(apps.valid() && apps.stack.blurs()==6);
        store.publish(apps.stack,a.stack);
        assert(!store.captures_unchanged(apps.stack,a.stack) && !store.fuse_bottom(apps));
        store.publish(apps.stack,apps.stack);
        assert(store.captures_unchanged(apps.stack,apps.stack));
        auto moved=apps.stack;
        ++moved.panes[0].left;
        assert(!store.captures_unchanged(moved,apps.stack));
        moved=apps.stack;
        moved.panes[0].id=99;
        assert(!store.captures_unchanged(moved,apps.stack));
        moved=apps.stack;
        moved.panes[0].mode=2;
        assert(!store.captures_unchanged(moved,apps.stack));
        moved=apps.stack;
        moved.panes[0].mode=3;
        assert(!moved.valid());
        store.release([&](uint32_t*){--used;});
        assert(!used && !store.enabled);
        puts("15A eight independent blur bounds, snapshot ownership, clipped damage and release passed");
    }
}
