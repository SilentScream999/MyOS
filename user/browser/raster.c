#include "raster.h"
#include "graphics.h"
#include <sys/mman.h>
#include <string.h>

// Only one packet stream is in flight. The UI never waits for space in
// either IPC queue. Discard frames for older navigation and scroll state.
typedef struct {
    unsigned char runs[PAINT_LIMIT];
    PaintFrame frame;
    uint64_t revision;
    unsigned offset;
    int header;
} Submission;
static Submission active;
static uint32_t child;
static IpcSurface cache;
static uint64_t displayed,requested,deadline;
static int disabled,collecting;

static void drop(void){
    if(cache.address)munmap((void*)cache.address,cache.width*cache.height*4);
    cache.address=displayed=0;
}
static void reap(void){
    uint64_t status;
    if(child&&native_platform_call(212,child,(uintptr_t)&status,0)!=0)child=0;
}
void raster_close(void){
    drop();
    if(child){
        browser_ipc(child,IPC_CLOSE,NULL,0);
        // The helper also sees EOF on orphaning. A hung child must not
        // prevent window closure.
        reap();
    }
    disabled=1;
    active.revision=0;
}
int raster_begin(uint64_t revision,unsigned w,unsigned h){
    collecting=0;
    if(disabled||!revision||!w||!h||w>4096||h>4096||w*h>IPC_MAX_PIXELS)return 0;
    if(active.revision||(displayed==revision&&cache.width==w&&cache.height==h))return 1;
    if(!child){
        int64_t peer=browser_spawn("/share/system/webpaint.wiz");
        if(peer<=0){disabled=1;return 0;}
        child=peer;
    }
    active.frame=(PaintFrame){w,h,0};
    requested=revision;
    collecting=1;
    return 1;
}
void raster_text(int x,int y,unsigned size,const char* text,unsigned count,uint32_t color){
    if(collecting!=1||!count)return;
    PaintRun run={x,y,size,count,0,color};
    unsigned n=active.frame.length;
    if(count>255||size>32||!size||count+sizeof(run)>PAINT_LIMIT-n||
       run.x!=x||run.y!=y){collecting=-1;return;}
    memcpy(active.runs+n,&run,sizeof(run));
    memcpy(active.runs+n+sizeof(run),text,count);
    active.frame.length+=sizeof(run)+count;
}
int raster_draw(uint32_t* destination){
    if(collecting<0)return RASTER_LOCAL;
    if(collecting){
        if(!active.frame.length)return RASTER_LOCAL;
        active.revision=requested;
        active.offset=active.header=0;
        deadline=native_monotonic_ms()+3000;
        collecting=0;
    }else if(cache.address&&!active.revision){
        graphics_copy(destination,(void*)cache.address,cache.width,cache.height);
    }
    return active.revision?RASTER_PENDING:RASTER_READY;
}
int raster_tick(void){
    if(disabled){reap();return 0;}
    if(!active.revision)return 0;
    if(native_monotonic_ms()>=deadline)goto fail;
    if(!active.header){
        int n=browser_ipc(child,IPC_SEND,&active.frame,sizeof(PaintFrame));
        if(n==IPC_AGAIN)return 0;
        if(n!=sizeof(PaintFrame))goto fail;
        active.header=1;
    }
    while(active.offset<active.frame.length){
        unsigned n=active.frame.length-active.offset;
        if(n>IPC_MAX)n=IPC_MAX;
        int r=browser_ipc(child,IPC_SEND,active.runs+active.offset,n);
        if(r==IPC_AGAIN)return 0;
        if(r!=(int)n)goto fail;
        active.offset+=n;
    }
    IpcSurface surface;
    int r=browser_acquire(child,&surface);
    if(r==IPC_AGAIN)return 0;
    if(r<0)goto fail;
    drop();
    cache=surface;
    if(cache.width!=active.frame.width||cache.height!=active.frame.height)goto fail;
    displayed=active.revision;
    active.revision=0;
    return 1;
fail:
    raster_close();
    return 1;
}
