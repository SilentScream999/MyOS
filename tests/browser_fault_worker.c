// Included only in the local navigation fixture. Force a ring-3 page fault.
#include "user/browser/ipc.h"
void _start(void){
    if(browser_ipc(0,IPC_RESTRICT_WEBCORE,0,0)==0)
        __asm__ volatile("movl $1, (%%rax)" :: "a"(0x00000000bbadbeefull) : "memory");
    native_platform_call(60,1,0,0);
    for(;;){}
}
