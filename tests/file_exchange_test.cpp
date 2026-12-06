#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include "src/core/file_exchange.h"
static bool fail_allocation=false;
static void* allocate(uint64_t n){return fail_allocation?nullptr:malloc(n);}
static FileExchange store{allocate,free};
static FileExchangeRequest request;
static uint64_t publish(int window,unsigned count,bool move=false,bool drag=false){
    request={};request.count=count;request.move=move;assert(!store.call(window,FX_BEGIN,request));auto id=request.token;
    for(unsigned at=0;at<count;){unsigned n=count-at<32?count-at:32;request.index=at;request.count=n;
        for(unsigned i=0;i<n;++i)snprintf(request.paths[i],256,"/source/file-%05u",at+i);
        assert(!store.call(window,FX_WRITE,request));at+=n;}
    assert(!store.call(window,drag?FX_DRAG:FX_PUBLISH,request));return id;
}
int main(){
    auto first=publish(1,12000);assert(store.clipboard->remaining==12000);
    assert(!store.call(2,FX_ACQUIRE,request)&&request.token==first);auto reader=store.find(2)->read;
    auto second=publish(3,2,true);store.close(1);assert(reader->id==first);
    request.token=first;request.index=11999;request.count=1;assert(!store.call(2,FX_READ,request));assert(!strcmp(request.paths[0],"/source/file-11999"));
    assert(store.call(2,FX_CONSUME,request)<0); // copy snapshots never consume entries
    store.call(2,FX_RELEASE,request);
    assert(!store.call(4,FX_ACQUIRE,request)&&request.token==second);assert(store.call(5,FX_ACQUIRE,request)<0);
    request.token=second;request.index=0;assert(!store.call(4,FX_CONSUME,request));store.call(4,FX_RELEASE,request);
    assert(store.clipboard->remaining==1);assert(!store.call(5,FX_ACQUIRE,request));
    request.index=0;request.count=2;assert(!store.call(5,FX_READ,request)&&!request.paths[0][0]&&request.paths[1][0]);
    // Replacing a cut clipboard while it is leased cannot consume the new one.
    auto third=publish(6,3);request.token=second;request.index=1;assert(!store.call(5,FX_CONSUME,request));
    assert(store.clipboard->id==third&&store.clipboard->remaining==3);store.close(5);
    fail_allocation=true;request.count=100;assert(store.call(6,FX_BEGIN,request)<0&&store.clipboard->id==third);fail_allocation=false;
    request.count=2;assert(!store.call(6,FX_BEGIN,request));auto stage=request.token;
    request.index=0;request.count=1;strcpy(request.paths[0],"/source/../bad");assert(store.call(6,FX_WRITE,request)<0);
    assert(store.call(6,FX_PUBLISH,request)<0&&store.clipboard->id==third);store.call(6,FX_ABORT,request);
    request.token=stage;assert(store.call(6,FX_PUBLISH,request)<0);
    request.count=FILE_EXCHANGE_MAX+1;assert(store.call(6,FX_BEGIN,request)<0);
    // Drop delivery is one-shot, survives source closure after delivery, and
    // leaves the user's clipboard untouched. Closed/busy targets reject it.
    request.enabled=1;store.call(8,FX_TARGET,request);auto dragged=publish(7,600,false,true);
    store.pointer(8,250,180,1,false);
    store.call(8,FX_INFO,request);assert(request.info.drag_id==dragged&&request.info.target==8&&store.preview_count==600);
    request.token=dragged;request.enabled=1;request.move=1;assert(store.call(7,FX_FEEDBACK,request)<0);assert(!store.call(8,FX_FEEDBACK,request)&&store.feedback_mode==2);
    store.pointer(8,250,180,1,true);store.close(7);assert(!store.drag&&!store.preview_count&&store.clipboard->id==third);
    assert(!store.call(8,FX_TAKE_DROP,request)&&request.token==dragged&&request.info.mods==1);
    assert(store.call(8,FX_TAKE_DROP,request)<0);request.token=dragged;request.index=0;assert(!store.call(8,FX_CONSUME,request));
    store.close(8);
    publish(9,1,false,true);store.pointer(99,0,0,0,true);assert(!store.drag);
    publish(9,1,false,true);store.close(9);assert(!store.drag);
    request.enabled=1;store.call(10,FX_TARGET,request);publish(11,1,false,true);store.pointer(10,0,0,0,true);
    store.call(10,FX_REJECT_DROP,request);assert(store.call(10,FX_TAKE_DROP,request)<0);
    // The aggregate budget covers current clipboard, readers and staging.
    publish(12,FILE_EXCHANGE_MAX);publish(13,FILE_EXCHANGE_MAX);store.call(14,FX_ACQUIRE,request);
    publish(15,FILE_EXCHANGE_MAX);store.call(16,FX_ACQUIRE,request);publish(17,FILE_EXCHANGE_MAX);
    request.count=FILE_EXCHANGE_MAX;assert(store.call(18,FX_BEGIN,request)<0);
    for(int id=0;id<64;++id)store.close(id);store.clear_clipboard();assert(store.bytes==0);
    puts("PASS: shared file snapshots, exclusive cut leases, partial consume, atomic publish/failure, invalid paths, one-shot drops, closure and memory budget");
}
