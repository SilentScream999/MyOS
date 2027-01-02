#include "native_desktop.h"
#include "native_save_dialog.h"
#include "png_stream.h"
#include "native_memory.h"

namespace {
NativeSurface surface{};uint64_t window;NativeFileDialog picker;DesktopInfo desktop{};
NativeBuffer<uint32_t,DESKTOP_MAX_PIXELS> pixels;
bool dirty=true,exiting=false,has_picture=false,dragging=false,confirm_replace=false;
enum Job {IDLE,PREPARING,CAPTURING,READING,SAVING};Job job=IDLE;
uint64_t read_offset,save_fd=(uint64_t)-1;unsigned frames=0;
char message[192]="Capture the desktop, then drag on the preview to select a region.";
char target[256]="/home/screenshot.png",staged[256];
uint8_t output[65536];unsigned output_used=0;
PngStream encoder;
NativeBuffer<uint32_t,DESKTOP_MAX_PIXELS> preview_pixels;int preview_row;bool preview_pending=false;
struct Region {int x,y,w,h;};Region selection{},saved_crop{};
enum class Next {None,Close,Capture,Snip};
Next pending=Next::None;
bool saved=false,confirm_loss=false;
bool unsaved(){
    return has_picture&&(!saved||selection.x!=saved_crop.x||selection.y!=saved_crop.y||
                         selection.w!=saved_crop.w||selection.h!=saved_crop.h);
}
int drag_x,drag_y;
void note(const char* text){native_copy(message,sizeof(message),text);dirty=true;}
#include "screenshot_overlay.h"
Region preview(){
    int w=surface.w-40,h=surface.h-164;
    if(w<1)w=1;if(h<1)h=1;
    if(desktop.width&&desktop.height){if((uint64_t)w*desktop.height<(uint64_t)h*desktop.width)h=(uint64_t)w*desktop.height/desktop.width;else w=(uint64_t)h*desktop.width/desktop.height;}
    if(w<1)w=1;if(h<1)h=1;
    return {(surface.w-w)/2,76+(surface.h-164-h)/2,w,h};
}
void preview_work(){
    if(!preview_pending)return;auto r=preview();uint64_t count=(uint64_t)r.w*r.h;
    if(count>DESKTOP_MAX_PIXELS){preview_pending=false;note("Preview is too large. The original capture can still be saved.");return;}
    if(preview_pixels.capacity<count){
        // The old preview is invalid after resize. Release it before growing,
        // keeping a full 8 MP capture plus its preview within the 64 MiB heap.
        preview_pixels.reset();
        int rc=native_app_heap.prepare(count*4,256*1024);if(rc>0)return;
        if(rc<0||!preview_pixels.ensure(count,false)){preview_pending=false;note("Not enough preview memory. The original capture can still be saved.");return;}
        return;
    }
    int rows=16384/r.w;if(rows<1)rows=1;if(rows>4)rows=4;
    int end=preview_row+rows;if(end>r.h)end=r.h;
    for(int y=preview_row;y<end;++y)for(int x=0;x<r.w;++x)
        preview_pixels[y*r.w+x]=pixels[(uint64_t)y*desktop.height/r.h*desktop.width+(uint64_t)x*desktop.width/r.w]|0xff000000;
    preview_row=end;if(end==r.h){preview_pending=false;dirty=true;}
}
void cleanup_save(){
    if(save_fd!=(uint64_t)-1)sys_close(save_fd);save_fd=-1;output_used=0;
    if(staged[0])sys_unlink(staged);staged[0]=0;
}
void cancel(){
    pending=Next::None;confirm_loss=false;
    native_desktop(0,SNIP_TAKE_REQUEST);
    if(job==PREPARING||job==CAPTURING||job==READING)native_desktop(window,CAPTURE_RELEASE);
    if(job==SAVING)cleanup_save();if(snip_mode)finish_snip(false);
    job=IDLE;dragging=false;note("Cancelled.");
}
bool flush(){
    if(!output_used)return true;
    uint64_t n=sys_write(save_fd,(const char*)output,output_used);
    if(n!=output_used)return false;output_used=0;return true;
}
bool sink(void*,const uint8_t* data,unsigned bytes){
    while(bytes){unsigned n=sizeof(output)-output_used;if(n>bytes)n=bytes;
        memcpy(output+output_used,data,n);output_used+=n;data+=n;bytes-=n;
        if(output_used==sizeof(output)&&!flush())return false;}
    return true;
}
void begin_capture(bool snip=false){
    if(job!=IDLE)return;
    if(!native_desktop_info(window,desktop)||(uint64_t)desktop.width*desktop.height>DESKTOP_MAX_PIXELS){native_desktop(window,SNIP_SHOW_WINDOW);note("Capture supports displays up to 8 MP.");return;}
    // Claim the frozen snapshot and Escape routing immediately. User backing
    // is prepared in bounded steps while the existing capture service runs.
    if(native_desktop(window,CAPTURE_BEGIN,nullptr,snip?1:0)!=0){native_desktop(window,SNIP_SHOW_WINDOW);note("Capture is busy or there is not enough memory. Try again.");return;}
    snip_mode=snip;
    saved=false;has_picture=false;preview_pending=false;job=PREPARING;note("Preparing capture...");
}
void resume_action(){
    auto action=pending;pending=Next::None;confirm_loss=false;dirty=true;
    if(action==Next::Close)exiting=true;
    else if(action!=Next::None)begin_capture(action==Next::Snip);
}
void request_action(Next action){
    if(job==SAVING){if(action==Next::Close)pending=action;return;}
    if(job!=IDLE&&action!=Next::Close)return;
    pending=action;dragging=false;
    if(!unsaved()||snip_mode){resume_action();return;}
    if(action==Next::Snip)native_desktop(window,SNIP_SHOW_WINDOW);
    confirm_loss=true;dirty=true;
}
void start_png(){
    confirm_replace=false;if(job!=IDLE||!has_picture)return;
    // A per-process staging name in the destination directory enables atomic
    // publication without damaging an existing screenshot on cancel/failure.
    char parent[256];native_copy(parent,256,target);unsigned n=native_length(parent);while(n&&parent[n-1]!='/')--n;
    char id[24];native_number(native_call(39),id);const char* prefix=".screenshot-";
    unsigned k=0;memcpy(staged,parent,n);while(prefix[k]){if(n==255){note("Destination path is too long.");staged[0]=0;return;}staged[n++]=prefix[k++];}
    k=0;while(id[k]){if(n==255){note("Destination path is too long.");staged[0]=0;return;}staged[n++]=id[k++];}staged[n]=0;
    file_info info{};if(sys_stat(staged,&info)==0){staged[0]=0;note("A temporary screenshot already exists in this folder. Choose another folder.");return;}
    save_fd=sys_open(staged,0x241);
    if(save_fd==(uint64_t)-1){staged[0]=0;note("Cannot write in the destination folder.");return;}
    output_used=0;Region r=selection.w&&selection.h?selection:Region{0,0,(int)desktop.width,(int)desktop.height};
    if(!encoder.begin(pixels,desktop.width,desktop.height,r.x,r.y,r.w,r.h,sink,nullptr)){cleanup_save();note("Cannot start PNG encoding.");return;}
    job=SAVING;note("Saving PNG... You can cancel while this runs.");
}
void begin_save(){
    start_png();
    if(job!=SAVING)pending=Next::None;
}
void save_picker(){
    if(job==IDLE&&has_picture&&!native_save_as(picker,target)){
        pending=Next::None;note("Could not open the save dialog.");
    }
}
void work(){
    if(job==PREPARING){
        uint64_t count=(uint64_t)desktop.width*desktop.height;
        if(pixels.capacity<count){
            int rc=native_app_heap.prepare(count*4,256*1024);
            if(rc>0)return;
            if(rc<0||!pixels.ensure(count,false)){cancel();native_desktop(window,SNIP_SHOW_WINDOW);note("Not enough capture memory.");return;}
            return;
        }
        job=CAPTURING;note("Capturing desktop...");
    }else if(job==CAPTURING){
        if(!native_desktop_info(window,desktop)){cancel();note("Could not obtain capture status.");return;}
        if((uint64_t)desktop.width*desktop.height>pixels.capacity){cancel();note("Display changed. Capture again.");return;}
        if(desktop.capture_state==3){cancel();note("Capture failed; the desktop is still available.");}
        else if(desktop.capture_state==2){job=READING;read_offset=0;}
    }else if(job==READING){
        uint64_t total=(uint64_t)desktop.width*desktop.height*4,n=total-read_offset;if(n>DESKTOP_CHUNK)n=DESKTOP_CHUNK;
        if(native_desktop(window,CAPTURE_READ,(uint8_t*)pixels.data+read_offset,read_offset,n)!=(int64_t)n){cancel();note("Could not read the captured image.");return;}
        read_offset+=n;
        if(read_offset==total){native_desktop(window,CAPTURE_RELEASE,nullptr,snip_mode?1:0);job=IDLE;has_picture=true;preview_pending=!snip_mode;preview_row=0;selection={};note("Captured. Drag on the preview for a region, or save the full desktop.");}
    }else if(job==SAVING){
        int rc=encoder.step();
        if(rc<0){pending=Next::None;cleanup_save();job=IDLE;note("PNG write failed. The destination file was kept.");}
        else if(!rc){
            bool ok=flush()&&(int64_t)native_call(74,save_fd)==0;sys_close(save_fd);save_fd=-1;
            if(ok)ok=sys_publish(staged,target)==0;
            cleanup_save();job=IDLE;
            if(ok){saved=true;saved_crop=selection;resume_action();}
            else pending=Next::None;
            if(job==IDLE)note(ok?"Screenshot saved.":"Could not publish the PNG. The destination file was kept.");
        }
    }
    if(job!=IDLE&&frames%30==0)dirty=true;
}
NativeToolbarFocus toolbar_focus;
bool enabled(int i){return i==0?job==IDLE:i==3?job!=IDLE:job==IDLE&&has_picture&&(i!=2||(selection.w&&selection.h));}
NativeToolbarButton control(int i){
    static constexpr NativeToolbarButton buttons[]={
        {20,18,156,34,NativeIcon::ActualSize,"Capture desktop",nullptr},
        {188,18,118,34,NativeIcon::Check,"Save PNG...",nullptr},
        {318,18,130,34,NativeIcon::Fit,"Clear region",nullptr},
        {460,18,100,34,NativeIcon::Stop,"Cancel",nullptr}};
    return buttons[i];
}
void draw(){
    surface.rect(0,0,surface.w,surface.h,0xff1a1925);auto r=preview();
    surface.rect(20,70,surface.w-40,surface.h-152,0xff252335);
    if(has_picture){if(!preview_pending&&preview_pixels.capacity>=(uint64_t)r.w*r.h)for(int y=0;y<r.h;++y)memcpy(surface.pixels+(r.y+y)*surface.w+r.x,preview_pixels+y*r.w,r.w*4);
        if(selection.w&&selection.h){int x=r.x+(int64_t)selection.x*r.w/desktop.width,y=r.y+(int64_t)selection.y*r.h/desktop.height;
            int w=(int64_t)selection.w*r.w/desktop.width,h=(int64_t)selection.h*r.h/desktop.height;
            surface.rect(x,y,w,2,0xffc9b5ff);surface.rect(x,y+h-2,w,2,0xffc9b5ff);surface.rect(x,y,2,h,0xffc9b5ff);surface.rect(x+w-2,y,2,h,0xffc9b5ff);}
    }else surface.centered_text(r.x,r.y,r.w,r.h,"Your capture will appear here",0xffb9aecb,18);
    for(int i=0;i<4;++i)control(i).draw(surface,enabled(i));
    if(toolbar_focus.index>=0&&enabled(toolbar_focus.index)&&!confirm_replace&&!confirm_loss)
        toolbar_focus.draw(surface,control(toolbar_focus.index));
    if(job==READING||job==SAVING){uint64_t total=job==READING?(uint64_t)desktop.width*desktop.height*4:encoder.total;
        uint64_t done=job==READING?read_offset:encoder.done;native_dialog_progress(surface,20,surface.h-68,surface.w-40,total?done*(surface.w-40)/total:0);}
    surface.text(20,surface.h-45,message,0xffc6bfd8,surface.w-20,12);
    if(has_picture){char w[24],h[24];Region crop=selection.w&&selection.h?selection:Region{0,0,(int)desktop.width,(int)desktop.height};native_number(crop.w,w);native_number(crop.h,h);
        surface.text(20,surface.h-23,w,0xffa49bb6,0,12);surface.text(76,surface.h-23,"x",0xffa49bb6,0,12);surface.text(96,surface.h-23,h,0xffa49bb6,0,12);
        surface.text(172,surface.h-23,"Cursor omitted | Ctrl+N capture | Ctrl+S save",0xffa49bb6,surface.w-20,12);}
    if(confirm_loss)NativeSavePrompt(surface).draw(surface,"Screenshot");
    else if(confirm_replace)NativeSavePrompt(surface,{},true).draw(surface,target);
    dirty=(int64_t)native_call(222,window)<0;
}
void select_point(int mx,int my,bool start){
    auto r=preview();int x=(int64_t)(mx-r.x)*desktop.width/r.w,y=(int64_t)(my-r.y)*desktop.height/r.h;
    if(x<0)x=0;if(y<0)y=0;if(x>(int)desktop.width)x=desktop.width;if(y>(int)desktop.height)y=desktop.height;
    if(start){drag_x=x;drag_y=y;selection={};dragging=true;}
    else{selection={x<drag_x?x:drag_x,y<drag_y?y:drag_y,x<drag_x?drag_x-x:x-drag_x,y<drag_y?drag_y-y:y-drag_y};}
    dirty=true;
}
void event(const NativeEvent& e){
    if(e.type==7){if(!picker.window&&!confirm_replace&&!confirm_loss)request_action(Next::Close);return;}
    if(e.type==8){if(native_accept_resize(window,surface)){dirty=true;if(has_picture){preview_pending=true;preview_row=0;}}return;}
    if(snip_mode){if(e.type==5&&e.key==27)cancel();return;}
    if(picker.window)return;
    if(confirm_replace||confirm_loss){
        NativeSavePrompt prompt(surface,{},confirm_replace);
        if(e.type==5)dirty=true;
        auto choice=e.type==5?prompt.navigate(e.key,e.mods,prompt.replacing):e.type==1&&e.key==1?prompt.click(e.x,e.y):NativeSavePrompt::Wait;
        if(choice==NativeSavePrompt::Save){
            if(confirm_replace)begin_save();
            else {confirm_loss=false;dirty=true;save_picker();}
        }else if(choice==NativeSavePrompt::Discard)resume_action();
        else if(choice==NativeSavePrompt::Cancel){pending=Next::None;confirm_loss=confirm_replace=false;dirty=true;}
        return;
    }
    auto action=[](int i){
        if(i==0)request_action(Next::Capture);else if(i==1)save_picker();else if(i==2){selection={};dirty=true;}else cancel();
    };
    if(toolbar_focus.event(e,4,enabled,action,dirty))return;
    if(e.type==5){
        if(e.key==27){if(job!=IDLE)cancel();else{selection={};dragging=false;dirty=true;}}
        else if((e.mods&1)&&(e.key=='n'||e.key=='N'))request_action(Next::Capture);
        else if((e.mods&1)&&(e.key=='s'||e.key=='S'))save_picker();return;
    }
    if(e.type==1&&e.key==1){
        for(int i=0;i<4;++i)if(control(i).hit(e.x,e.y)){
            if(enabled(i))action(i);return;}
        auto r=preview();if(has_picture&&job==IDLE&&e.x>=r.x&&e.x<r.x+r.w&&e.y>=r.y&&e.y<r.y+r.h)select_point(e.x,e.y,true);
    }else if(e.type==3&&dragging)select_point(e.x,e.y,false);
    else if(e.type==2&&dragging){select_point(e.x,e.y,false);dragging=false;}
}
}
#ifndef NATIVE_HOST_TEST
extern "C" void _start(){
    bool requested=native_desktop(0,SNIP_TAKE_REQUEST)==1;shortcut_launch=requested;
    window=requested?native_desktop(0,SNIP_CREATE_TOOL):native_call(200,(uint64_t)"Screenshot",180,90,760,520);
    if(window)surface={(uint32_t*)native_call(203,window),760,520};
    if(!surface.pixels){native_call(60,1);for(;;){}}
    native_enable_resize(window,600,360,surface);native_desktop_info(window,desktop);
    if(requested)begin_capture(true);
    while(!exiting){NativeEvent e{};for(int n=0;n<64&&native_call(205,window,(uint64_t)&e);++n)event(e);
        for(int n=0;n<64&&overlay_window&&native_call(205,overlay_window,(uint64_t)&e);++n)overlay_event(e);
        for(int n=0;n<64&&picker.window&&native_call(205,picker.window,(uint64_t)&e);++n){auto r=picker.event(e,frames);
            if(r==NativeFileDialog::ACCEPT){
                unsigned n=native_length(picker.result);bool png=n>=4&&picker.result[n-4]=='.';
                const char* extension="png";for(unsigned i=0;png&&i<3;++i){char c=picker.result[n-3+i];if(c>='A'&&c<='Z')c+=32;if(c!=extension[i])png=false;}
                if(!png){if(n+4>=sizeof(target)){picker.tell("The PNG filename is too long.");continue;}memcpy(picker.result+n,".png",5);}
                native_copy(target,256,picker.result);picker.hide();file_info info{};
                if(sys_stat(target,&info)==0){confirm_replace=true;dirty=true;}else begin_save();}
            else if(r==NativeFileDialog::CANCEL){picker.hide();pending=Next::None;dirty=true;}}
        if(exiting)break;
        if(snip_mode)native_desktop(0,SNIP_TAKE_REQUEST);
        else if(job==IDLE&&!picker.window&&!confirm_replace&&!confirm_loss&&native_desktop(0,SNIP_TAKE_REQUEST)==1)request_action(Next::Snip);
        work();overlay_work();if(!snip_mode){preview_work();if(dirty)draw();}if(picker.window){picker.tick(frames);if(picker.dirty)picker.render();}
        ++frames;native_call(35,job==IDLE&&!preview_pending&&(!snip_mode||overlay_visible&&!snip_outline_pending())?16:2);
    }
    cancel();picker.hide();native_call(60,0);for(;;){}
}
#endif
