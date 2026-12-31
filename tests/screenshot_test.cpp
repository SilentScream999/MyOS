#include <cassert>
#include <cstring>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#define NATIVE_HOST_TEST
#include "user/screenshot.cpp"
static std::map<std::string,std::vector<uint8_t>> files;static std::string writing;static bool write_failure,publish_failure;
static unsigned capture_state;static uint64_t max_read;
static std::vector<uint32_t> overlay_mock(640*400);static bool overlay_focus=true;static unsigned overlay_closes;
static uint64_t damage_pixels;
static SelectionOutline submitted_outline{};static unsigned outline_commits;
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e){
    switch(n){
    case 39:return 123;
    case 203:return (uint64_t)overlay_mock.data();
    case 202:++overlay_closes;return 0;
    case 204:assert(b+d<=640&&c+e<=400);damage_pixels+=d*e;return 0;
    case 4:if(!files.count((char*)a))return -1;*(file_info*)b={};((file_info*)b)->type=1;return 0;
    case 2:writing=(char*)a;files[writing]={};return 10;
    case 1:if(write_failure)return -1;files[writing].insert(files[writing].end(),(uint8_t*)b,(uint8_t*)b+c);return c;
    case 3:case 74:case 222:return 0;
    case 87:files.erase((char*)a);return 0;
    case 229:if(a!=3||publish_failure)return -1;files[(char*)c]=files[(char*)b];files.erase((char*)b);return 0;
    case DESKTOP_SYSCALL:
        if(b==SNIP_CREATE_OVERLAY)return 2;
        if(b==SNIP_SET_SELECTION){assert(a==2&&!d&&e==sizeof(SelectionOutline));
            submitted_outline=*(const SelectionOutline*)c;assert(submitted_outline.valid(640,400));++outline_commits;return 0;}
        if(b==SNIP_SHOW_WINDOW)return d==1?overlay_focus:0;
        if(b==DESKTOP_INFO){*(DesktopInfo*)c={640,400,0,capture_state,15,{}};return 0;}
        if(b==CAPTURE_BEGIN){capture_state=2;return 0;}
        if(b==CAPTURE_RELEASE){capture_state=0;return 0;}
        if(b==CAPTURE_READ){assert(e<=DESKTOP_CHUNK);if(e>max_read)max_read=e;memset((void*)c,0x77,e);return e;}
        return -1;
    default:return -1;
    }
}
int main(int argc,char** argv){
    assert(argc==2);window=1;std::vector<uint32_t> canvas(760*520);surface={canvas.data(),760,520};
    assert(!pixels.capacity&&!preview_pixels.capacity&&!native_app_heap.committed);
    begin_capture();assert(job==PREPARING&&capture_state==2);work();cancel();
    assert(job==IDLE&&!capture_state&&!has_picture&&!pixels.capacity);
    begin_capture();assert(job==PREPARING);
    while(job!=IDLE){auto before=native_memory::requested_bytes;work();assert(native_memory::requested_bytes-before<=256*1024);}
    assert(has_picture&&max_read==DESKTOP_CHUNK&&!capture_state);
    event({7,0,0,0,0,0});assert(confirm_loss&&!exiting&&unsaved());
    event({5,0,0,27,0,0});assert(!confirm_loss&&!exiting&&unsaved());
    event({5,0,0,'n',1,0});assert(confirm_loss&&job==IDLE);
    event({5,0,0,27,0,0});assert(!confirm_loss&&has_picture&&pending==Next::None);
    while(preview_pending)preview_work();auto r=preview();select_point(r.x+r.w,r.y+r.h,true);select_point(r.x-50,r.y-50,false);dragging=false;
    assert(selection.x==0&&selection.y==0&&selection.w==640&&selection.h==400);
    select_point(r.x+20,r.y+20,true);select_point(r.x+100,r.y+70,false);dragging=false;assert(selection.w>0&&selection.h>0);
    native_copy(target,256,"/home/shot.png");files[target]={1,2,3};auto original=files[target];
    begin_save();assert(job==SAVING);work();cancel();assert(files[target]==original&&!files.count("/home/.screenshot-123"));
    write_failure=true;begin_save();while(job!=IDLE)work();assert(files[target]==original);write_failure=false;
    publish_failure=true;pending=Next::Close;begin_save();while(job!=IDLE)work();assert(files[target]==original);publish_failure=false;assert(unsaved()&&!exiting&&pending==Next::None);
    begin_save();while(job!=IDLE)work();assert(files[target].size()>40&&!unsaved());assert(!files.count("/home/.screenshot-123"));draw();
    FILE* out=fopen(argv[1],"wb");assert(out);fprintf(out,"P6\n760 520\n255\n");for(auto p:canvas){char rgb[]={(char)(p>>16),(char)(p>>8),(char)p};fwrite(rgb,1,3,out);}fclose(out);
    // Maximize fits the viewport, rather than retaining the old 720x400 cap.
    // Resizing during preparation restarts cleanly; allocation stays bounded.
    auto saved_selection=selection;canvas.resize(1920*1000);surface={canvas.data(),1920,1000};
    preview_pending=true;preview_row=0;auto larger=preview();assert(larger.w>r.w&&larger.h>r.h);
    while(preview_pending){
        auto before=native_memory::requested_bytes;int row=preview_row;preview_work();
        assert(native_memory::requested_bytes-before<=256*1024);
        assert((preview_row-row)*larger.w<=16384);
    }
    assert((int64_t)larger.w*desktop.height-(int64_t)larger.h*desktop.width<(int)desktop.width);
    assert(!memcmp(&selection,&saved_selection,sizeof(selection)));draw();
    assert(canvas[larger.y*surface.w+larger.x]==0xff777777);
    assert(canvas[(larger.y+larger.h-1)*surface.w+larger.x+larger.w-1]==0xff777777);
    auto retained=native_app_heap.committed;
    surface={canvas.data(),760,520};preview_pending=true;preview_row=0;while(preview_pending)preview_work();
    begin_capture(true);while(job!=IDLE)work();while(!overlay_visible)overlay_work();assert(snip_mode&&overlay_window);
    assert(overlay_mock[300*640+10]==snip_dim(0x77777777));
    auto fixed_capture=overlay_mock;auto commits=outline_commits;
    overlay_event({1,40,70,1,0,0});
    for(int x=100;x<=400;x+=10)overlay_event({3,x,200,1,0,0});
    assert(snip_outline_pending());overlay_work();assert(!snip_outline_pending()&&outline_commits==commits+1);
    assert(submitted_outline.x==40&&submitted_outline.y==70&&submitted_outline.w==360&&submitted_outline.h==130);
    overlay_work();assert(outline_commits==commits+1);
    // Reverse and shrink without touching any pixels of the visible capture.
    overlay_event({3,10,30,1,0,0});overlay_work();assert(submitted_outline.x==10&&submitted_outline.y==30&&submitted_outline.w==30&&submitted_outline.h==40);
    overlay_event({3,400,200,1,0,0});overlay_work();
    assert(overlay_mock==fixed_capture&&!damage_pixels&&pixels[100*640+100]==0x77777777);
    overlay_event({2,400,200,1,0,0});assert(!snip_mode&&!overlay_window&&selection.w==360&&selection.h==130&&overlay_closes==1);
    begin_capture(true);while(job!=IDLE)work();while(!overlay_visible)overlay_work();
    overlay_event({5,0,0,27,0,0});assert(!snip_mode&&!exiting&&!overlay_window);
    begin_capture(true);while(job!=IDLE)work();while(!overlay_visible)overlay_work();overlay_focus=false;overlay_work();assert(!snip_mode&&!overlay_window);
    puts("PASS: screenshot transfer bounds, reverse/clamped region selection, cancel, write/publish failure and successful save");
    assert(native_app_heap.committed==retained);
    // A 4K capture and fitted maximized preview must coexist within the same
    // private heap, without a temporary old+new preview allocation peak.
    pixels.reset();preview_pixels.reset();desktop.width=3840;desktop.height=2160;
    uint64_t count=(uint64_t)desktop.width*desktop.height;
    while(true){auto before=native_memory::requested_bytes;int rc=native_app_heap.prepare(count*4,256*1024);
        assert(native_memory::requested_bytes-before<=256*1024&&rc>=0);if(!rc)break;}
    assert(pixels.ensure(count,false));memset(pixels.data,0x42,count*4);
    canvas.resize(3840*2110);surface={canvas.data(),3840,2110};preview_pending=true;preview_row=0;
    auto full=preview();
    while(preview_pending){auto before=native_memory::requested_bytes;int row=preview_row;preview_work();
        assert(native_memory::requested_bytes-before<=256*1024&&(preview_row-row)*full.w<=16384);}
    assert(preview_pixels.capacity>720*400&&preview_pixels[full.w*full.h-1]==0xff424242);
    assert(native_app_heap.committed<=64ull*1024*1024);
    puts("PASS: maximized/restore preview pixels, aspect ratio, selection preservation and bounded 4K preparation/resampling");
}
