#ifndef WYZAR_FILE_EXCHANGE_PROTOCOL_H
#define WYZAR_FILE_EXCHANGE_PROTOCOL_H
#include <stdint.h>
// Typed file offers are independent of the text clipboard's size/history.
constexpr unsigned FILE_EXCHANGE_SYSCALL=230,FILE_EXCHANGE_CHUNK=32,FILE_EXCHANGE_MAX=32768;
enum FileExchangeAction : unsigned {
    FX_INFO,FX_BEGIN,FX_WRITE,FX_PUBLISH,FX_ABORT,FX_ACQUIRE,FX_READ,FX_RELEASE,
    FX_CONSUME,FX_TARGET,FX_DRAG,FX_CANCEL_DRAG,FX_TAKE_DROP,FX_CHANGED,FX_REJECT_DROP,FX_FEEDBACK
};
struct FileExchangeInfo {
    uint64_t id=0,changes=0,drag_id=0;
    uint32_t count=0,remaining=0,move=0,busy=0,drag_count=0,drop=0,mods=0;
    int32_t source=-1,target=-1,x=0,y=0;
    char first[256]{};
};
struct FileExchangeRequest {
    uint64_t token=0;
    uint32_t index=0,count=0,move=0,enabled=0;
    FileExchangeInfo info{};
    char paths[FILE_EXCHANGE_CHUNK][256]{};
};
#endif
