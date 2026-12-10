#ifndef WYZAR_NATIVE_LIST_H
#define WYZAR_NATIVE_LIST_H
#include "native_ui.h"
#include "native_memory.h"
// Back slabs on first use, preserving the shared 24 MiB workspace bound.
static constexpr unsigned native_list_slab_bytes=16384,native_list_slabs=1536;
static void* native_list_memory[native_list_slabs];
static bool native_list_used[native_list_slabs];
static unsigned native_list_in_use=0;
static void* native_list_allocate(){
    for(unsigned i=0;i<native_list_slabs;++i)if(!native_list_used[i]){
        if(!native_list_memory[i])native_list_memory[i]=native_app_heap.allocate(native_list_slab_bytes);
        void* block=native_list_memory[i];if(!block)return nullptr;
        native_list_used[i]=true;++native_list_in_use;
        memset(block,0,native_list_slab_bytes);return block;}return nullptr;
}
static void native_list_release(void* block){if(!block)return;
    for(unsigned i=0;i<native_list_slabs;++i)if(native_list_memory[i]==block){
        if(native_list_used[i]){native_list_used[i]=false;--native_list_in_use;}return;}}
template<class T> struct NativeList {
    static constexpr unsigned per_slab=native_list_slab_bytes/sizeof(T);
    static_assert(per_slab>0);
    T* slabs[native_list_slabs]{};unsigned slab_count=0;
    bool ensure(unsigned count){
        unsigned need=count/per_slab+(count%per_slab!=0),old=slab_count;if(need>native_list_slabs)return false;
        while(slab_count<need){auto* block=(T*)native_list_allocate();if(!block){while(slab_count>old)native_list_release(slabs[--slab_count]);return false;}slabs[slab_count++]=block;}
        return true;
    }
    T& operator[](unsigned i){return slabs[i/per_slab][i%per_slab];}
    const T& operator[](unsigned i)const{return slabs[i/per_slab][i%per_slab];}
    void clear(){while(slab_count){--slab_count;native_list_release(slabs[slab_count]);slabs[slab_count]=nullptr;}}
    void swap(NativeList& other){for(unsigned i=0;i<native_list_slabs;++i){T* p=slabs[i];slabs[i]=other.slabs[i];other.slabs[i]=p;}unsigned n=slab_count;slab_count=other.slab_count;other.slab_count=n;}
};
using NativePath=char[256];
#endif
