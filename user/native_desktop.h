#ifndef WYZAR_NATIVE_DESKTOP_H
#define WYZAR_NATIVE_DESKTOP_H
#include "native_ui.h"
#include "src/gui/desktop_protocol.h"
static int64_t native_desktop(uint64_t window,unsigned op,void* data=nullptr,uint64_t offset=0,uint64_t bytes=0){
    return (int64_t)native_call(DESKTOP_SYSCALL,window,op,(uint64_t)data,offset,bytes);
}
static bool native_desktop_info(uint64_t window,DesktopInfo& info){return native_desktop(window,DESKTOP_INFO,&info,0,sizeof(info))==0;}
#endif
