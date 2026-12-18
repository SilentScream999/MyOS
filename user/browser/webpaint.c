// Standalone software renderer. The wire format carries coordinates and
// UTF-8 only. No parent pointers, URLs, TLS buffers or font data cross IPC.
#include "engine.h"
#include "graphics.h"
#include "raster.h"
#include <string.h>
#include <sys/mman.h>
static unsigned char runs[PAINT_LIMIT];
static int receive(void* out,unsigned size,int idle){
    for(;;){
        int n=browser_ipc(0,IPC_RECV,out,size);
        if(n!=IPC_AGAIN)return n;
        native_platform_call(35,idle?16:1,0,0);
    }
}
static int serve(void){
    if(!browser_text_init())return 1;
    for(;;){
        PaintFrame frame;
        int n=receive(&frame,sizeof(frame),1);
        if(n==0)return 0;
        if(n!=sizeof(frame))return 2;
        unsigned w=frame.width,h=frame.height;
        if(!w||!h||w>4096||h>4096||w*h>IPC_MAX_PIXELS||
           !frame.length||frame.length>sizeof(runs))return 2;
        for(unsigned at=0;at<frame.length;){
            unsigned left=frame.length-at;
            n=receive(runs+at,left<IPC_MAX?left:IPC_MAX,0);
            if(n<=0)return 3;
            at+=n;
        }
        uint32_t* pixels=mmap(NULL,w*h*4,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        if(pixels==MAP_FAILED)return 4;
        if(!graphics_clear(pixels,w,h,PAINT_PAPER))
            for(unsigned i=0;i<w*h;++i)pixels[i]=PAINT_PAPER;
        for(unsigned at=0;at<frame.length;){
            PaintRun run;
            if(frame.length-at<sizeof(run))return 5;
            memcpy(&run,runs+at,sizeof(run));
            at+=sizeof(run);
            if(!run.count||run.count>frame.length-at||!run.size||run.size>32||run.reserved)return 6;
            browser_paint(pixels,w,h,run.x,run.y,run.size,(const char*)runs+at,run.count,run.color);
            at+=run.count;
        }
        if(browser_publish(pixels,w,h))return 7;
    }
}
void _start(void){
    browser_runtime_init();
    int result=serve();
    browser_text_shutdown();
    browser_runtime_shutdown();
    native_platform_call(60,result,0,0);
    for(;;){}
}
