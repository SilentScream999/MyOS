#pragma once
#include "content.h"
#include "script.h"
#include "src/core/ipc_abi.h"
extern "C" {
#include <string.h>
}

namespace reader {
// One page per channel. The guest enters this loop only after confinement.
// The offline integration test uses a socket pair with the same frames.
using Transfer = bool (*)(unsigned, void*, unsigned, unsigned);
inline int servePage(Transfer transfer)
{
    static char html[512*1024+1];
    static Document document;
    Request req{};
    LoadFrame loadFrame{};
    if(!transfer(IPC_RECV,&loadFrame,sizeof(loadFrame),1)||!decodeLoad(loadFrame,req)||
       !transfer(IPC_RECV,html,req.length,1))return 3;
    unsigned status=construct(document,html,req.length,req.scripting);
    for(;;){
        if(!status||!validate(document))return 4;
        bool live=req.interactive&&status==Scripted&&listening();
        if(!live)for(unsigned i=0;i<document.num;++i)
            if(action(document.runs[i].link))document.runs[i].link=0;
        Response response{status,document.num,document.used,document.linkUsed,document.limited,
                          live,live?script_delay():Idle,{}};
        memcpy(response.title,document.title,document.titleUsed);
        LayoutFrame layoutFrame{};
        if(!encodeLayout(layoutFrame,response)||!transfer(IPC_SEND,&layoutFrame,sizeof(layoutFrame),1)||
           !transfer(IPC_SEND,document.runs,response.runs*sizeof(Document::Run),1)||
           !transfer(IPC_SEND,document.body,response.bytes,1)||
           !transfer(IPC_SEND,document.links,response.links,1))return 5;
        if(!live)return 0;
        EventFrame frame{};
        PageEvent event{};
        if(!transfer(IPC_RECV,&frame,sizeof(frame),16))return 0;
        if(!decodeEvent(frame,event))return 6;
        status=update(document,event);
    }
}
}
