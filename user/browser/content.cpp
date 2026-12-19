#include "content.h"
#include "engine.h"
#include "ipc.h"
extern "C" {
#include <string.h>
}
using namespace reader;
static char html[512*1024+1];
static Document document;
static bool transfer(unsigned op,void* data,unsigned length){
    auto* p=(char*)data;
    while(length){
        int size=length>IPC_MAX?IPC_MAX:length;
        int r=browser_ipc(0,op,p,size);
        if(r==IPC_AGAIN){native_platform_call(35,1,0,0);continue;}
        if(r!=size)return false;
        p+=size;length-=size;
    }
    return true;
}
static int process(){
    // Fail closed on kernels without one-way IPC confinement.
    if(browser_ipc(0,IPC_RESTRICT_SELF,nullptr,0)!=0)return 1;
    if(browser_ipc(0,IPC_RESTRICT_SELF,nullptr,0)!=-1||
       browser_ipc(0,IPC_SPAWN,nullptr,0)!=-1||
       native_platform_call(SYS_PLATFORM_CLOCK,PLATFORM_CLOCK_GET,0,0)!=-1)return 2;
    Request req{};
    if(!transfer(IPC_RECV,&req,sizeof(req))||req.length>=sizeof(html)||req.scripting>1||
       !transfer(IPC_RECV,html,req.length))return 3;
    unsigned status=construct(document,html,req.length,req.scripting);
    if(!status||!validate(document))return 4;
    Response response{status,document.num,document.used,document.linkUsed,document.limited,{}};
    memcpy(response.title,document.title,document.titleUsed);
    return transfer(IPC_SEND,&response,sizeof(response))&&
        transfer(IPC_SEND,document.runs,response.runs*sizeof(Document::Run))&&
        transfer(IPC_SEND,document.body,response.bytes)&&
        transfer(IPC_SEND,document.links,response.links)?0:5;
}
extern "C" void _start(){
    browser_runtime_init();
    int rc=process();
    browser_runtime_shutdown();
    native_platform_call(60,rc,0,0);
    for(;;){}
}
