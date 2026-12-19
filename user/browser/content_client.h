#pragma once
#include "content.h"
#include "ipc.h"
namespace reader {
// Only one navigation owns the input buffer. Drain and reap cancelled
// workers separately, without accepting a message on a later navigation.
struct Client {
    uint32_t peer;
    static inline uint32_t retired[24];
    LoadFrame loadFrame;
    LayoutFrame layoutFrame;
    EventFrame event;
    bool updating;
    Request request;
    Response reply;
    Document result;
    unsigned stage,offset;
    uint64_t deadline;
    void reap(){
        for(auto& pid:retired){
            uint64_t status;
            if(pid&&native_platform_call(212,pid,(uintptr_t)&status,0)!=0)pid=0;
        }
    }
    void retire(Session& session){
        if(session.peer){
            browser_ipc(session.peer,IPC_CLOSE,nullptr,0);
            for(auto& pid:retired)if(!pid){pid=session.peer;break;}
        }
        session={};
    }
    void close(){
        if(!peer)return;
        Session session{peer};
        retire(session);
        peer=0;
    }
    bool dispatch(Session& session,uint64_t now){
        uint64_t elapsed=now-session.last;
        if(!encodeEvent(event,{session.pending,(unsigned)(elapsed>60000?60000:elapsed)}))return false;
        peer=session.peer;session.peer=0;
        session.pending=0;
        updating=true;request={0,1,1};reply={};result.clear();
        stage=offset=0;deadline=now+6000;
        return true;
    }
    void finish(Session& session,int status){
        if(status==Scripted&&reply.live){
            session.schedule(peer,reply.delay,native_monotonic_ms());
            peer=0;
        }else {close();session={};}
    }
    bool start(unsigned length,bool scripts,bool interactive){
        updating=false;
        close();reap();
        unsigned slots=0;
        for(auto pid:retired)if(!pid)++slots;
        if(slots<7||!encodeLoad(loadFrame,{length,scripts,interactive}))return false;
        auto pid=browser_spawn("/share/system/webcontent.wiz");
        if(pid<=0)return false;
        peer=pid;request={length,scripts,interactive};reply={};result.clear();
        stage=offset=0;deadline=native_monotonic_ms()+6000;
        return true;
    }
    // 0 pending, -1 failed, otherwise a validated result.
    int tick(char* page){
        if(native_monotonic_ms()>=deadline)return -1;
        for(unsigned steps=0;steps<16;++steps){
            void* data;unsigned n;
            switch(stage){
            case 0:
                if(updating){data=&event;n=sizeof(event);}
                else {data=&loadFrame;n=sizeof(loadFrame);}
                break;
            case 1:data=page;n=request.length;break;
            case 2:data=&layoutFrame;n=sizeof(layoutFrame);break;
            case 3:data=result.runs;n=reply.runs*sizeof(Document::Run);break;
            case 4:data=result.body;n=reply.bytes;break;
            case 5:data=result.links;n=reply.links;break;
            default:
                result.num=reply.runs;result.used=reply.bytes;result.linkUsed=reply.links;
                result.limited=reply.limited;result.body[reply.bytes]=result.links[reply.links]=0;
                for(unsigned i=0;reply.title[i];++i){
                    unsigned char c=reply.title[i];
                    if(c<32||c>=127)return -1;
                    result.title[result.titleUsed++]=c;
                }
                result.title[result.titleUsed]=0;
                return validate(result)?(int)reply.status:-1;
            }
            if(offset<n){
                int size=n-offset>IPC_MAX?IPC_MAX:n-offset;
                int r=browser_ipc(peer,stage<2?IPC_SEND:IPC_RECV,(char*)data+offset,size);
                if(r==IPC_AGAIN)return 0;
                if(r!=size)return -1;
                offset+=size;
                if(offset<n)continue;
            }
            if(stage==2&&(!decodeLayout(layoutFrame,reply)||!reply.valid(result)||
                (!request.scripting&&(reply.status==Scripted||reply.status==ScriptStopped))||(reply.live&&!request.interactive)||
                (updating&&reply.status!=Scripted&&reply.status!=ScriptStopped)))return -1;
            offset=0;++stage;
        }
        return 0;
    }
};
}
