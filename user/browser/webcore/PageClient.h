#pragma once
#include "PageWire.h"
#include "PassivePolicy.h"
#include "src/core/vm_abi.h"
#include "user/native_memory.h"
#include "user/browser/content_client.h"
#include "user/browser/media.h"
#include "user/browser/network.h"
#include "user/tls/download.h"

extern "C" int uncompress(unsigned char*,unsigned long*,const unsigned char*,unsigned long);

namespace WebFrame {
struct Surface {
    NativeBuffer<uint32_t,width*height> pixels;
    Reply info;
    reader::Session worker;
    uint64_t nextTick;
    unsigned requests;
    bool active;
    PassivePolicy policy;
    unsigned mappedBytes;
    uint16_t clickX,clickY;
    void clear(reader::Client& client){
        client.retire(worker);
        if(mappedBytes){
            native_platform_call(SYS_PRIVATE_VM,(uintptr_t)pixels.data,mappedBytes,VM_RELEASE);
            pixels={};
            mappedBytes=0;
        }else pixels.reset();
        clickX=clickY=0;
        info={};
    }
    int hit(int x,int y) const {
        for(unsigned i=0;i<info.count;++i){
            const auto& link=info.links[i];
            if(x>=link.left&&x<link.right&&y>=link.top&&y<link.bottom)return i+1;
        }
        return -1;
    }
};

struct Client {
    enum Stage { Start, Html, Request, Fetch, Size, Body, Metadata, Pixels, Repaint };
    uint32_t pid;
    Load load;
    Reply reply;
    Message message;
    Stage stage;
    unsigned offset,requests,length;
    AssetReply received;
    uint64_t deadline,hardDeadline;
    uint8_t compressed[maxBytes];
    char asset[maxResource+1];
    native_https::Download download;
    Surface* refreshing;
    PassivePolicy policy;

    void close(reader::Client& client){
        download.cancel();
        download.evict();
        if(pid){
            reader::Session session{pid};
            client.retire(session);
            pid=0;
        }
        refreshing=nullptr;
    }
    bool start(const char* url,unsigned size,Viewport view,const native_https::Response& response){
        bool active=!response.content_policy;
        policy.capture(response);
        if(pid||!size||size>512*1024)return false;
        unsigned slots=0;
        for(auto p:reader::Client::retired)if(!p)++slots;
        if(slots<7)return false;
        const char* worker="/share/system/webcore-page.elf";
#ifdef WYZAR_ASSET_TEST_PORT
        unsigned n=native_length(url);
        if(n>=6 && native_https::equal(url+n-6,6,"/fault"))
            worker="/share/system/fault-test.elf";
#endif
        auto child=browser_spawn(worker);
        if(child<=0||child>UINT32_MAX)return false;
        pid=child;
        stage=Start;
        requests=offset=0;
        load={view,unsigned(active),magic,size};
        native_copy(load.url,sizeof(load.url),url);
        deadline=native_monotonic_ms()+45000;
        hardDeadline=deadline+75000;
        return true;
    }
    void repaint(Surface& s,Viewport view,const char* url){
        pid=s.worker.peer;
        s.worker={};
        refreshing=&s;
        load.view=view;
        load.view.clickX=s.clickX;
        load.view.clickY=s.clickY;
        s.clickX=s.clickY=0;
        native_copy(load.url,sizeof(load.url),url);
        load.allowActive=s.active;
        policy=s.policy;
        stage=Repaint;
        requests=s.requests;
        offset=0;
        deadline=native_monotonic_ms()+7000;
        hardDeadline=deadline+38000;
    }
    void fetch(){
        using namespace native_https;
        length=0;
        stage=Size;
        Url origin,target;
        if(message.url[sizeof(message.url)-1]||!origin.parse(load.url)||
           !target.parse(message.url))return;
        bool same=target.port==origin.port&&equal(target.host,native_length(target.host),origin.host);
        if(!load.allowActive && ((message.kind!=Style && message.kind!=Image) ||
            !policy.permits(message.kind==Style,same,target)))return;
        download.publicOnly=!same;
#ifdef WYZAR_ASSET_TEST_PORT
        // Only the temporary test CA and its second fixture listener.
        if(target.literal && target.address==0x0a000202 && target.port==WYZAR_ASSET_TEST_PORT)
            download.publicOnly=false;
#endif
        if(download.publicOnly && target.port!=443)return;
        download.transport=message.kind==PublicData?&browser_public_data:&browser_resources;
        download.reader_formats=download.subresource=true;
        if(download.begin_page(message.url,asset,sizeof(asset),nullptr,0))stage=Fetch;
    }
    void progress(){
        using namespace native_https;
        download.step();
        if(download.active())return;
        stage=Size;
        // Serial asset downloads can outlast a single navigation timeout.
        // Allow progress to extend the idle deadline within the total budget.
        uint64_t next=native_monotonic_ms()+20000;
        if(next>deadline)deadline=next<hardDeadline?next:hardDeadline;
        auto& r=download.response;
        if(download.stage!=Download::Complete||(r.content_policy && (message.kind==Script||message.kind==PublicData))||
           (message.kind==PublicData&&(!r.publicRead||(r.media!=Response::Json&&r.media!=Response::Text)))||
           (message.kind==Style&&r.media!=Response::Css)||
           (message.kind==Image&&!r.image()&&r.media!=Response::Svg)||
           (message.kind==Script&&r.media!=Response::Javascript))return;
        length=r.received;
        if(r.gzip&&!browser_gzip(asset,&length,sizeof(asset)))length=0;
        if(length&&message.kind==Image){
            unsigned char first=asset[0];
            if((r.media==Response::Png&&first!=137)||(r.media==Response::Jpeg&&first!=255)||
                (r.media==Response::WebP&&first!='R'))length=0;
        }
    }
    int present(Surface& surface,reader::Client& client){
        NativeBuffer<uint32_t,width*height> next;
        unsigned long bytes=reply.rows*reply.columns*4;
        bool mapped=message.kind==SurfaceReady;
#ifdef WYZAR_ASSET_TEST_PORT
        // The local QEMU fixture must exercise ownership transfer.
        if(!mapped && reply.columns*reply.rows<=IPC_MAX_PIXELS)return -1;
#endif
        if(mapped){
            IpcSurface frame{};
            if(reply.bytes!=bytes||browser_acquire(pid,&frame)!=0)return -1;
            if(frame.width!=reply.columns||frame.height!=reply.rows){
                native_platform_call(SYS_PRIVATE_VM,frame.address,frame.width*frame.height*4,VM_RELEASE);
                return -1;
            }
            next.data=(uint32_t*)frame.address;
        }else if(!next.ensure(bytes/4,false)||
            uncompress(reinterpret_cast<unsigned char*>(next.data),&bytes,compressed,reply.bytes)
            ||bytes!=reply.rows*reply.columns*4){next.reset();return -1;}
        // A second click can arrive while the worker paints this frame.
        auto pendingX=surface.clickX, pendingY=surface.clickY;
        surface.clear(client);
        if(refreshing==&surface){
            surface.clickX=pendingX;
            surface.clickY=pendingY;
        }
        surface.pixels=next;
        surface.mappedBytes=mapped?bytes:0;
        surface.info=reply;
        surface.worker.peer=pid;
        surface.active=load.allowActive;
        surface.policy=policy;
        surface.requests=requests;
        surface.nextTick=native_monotonic_ms()+200;
        pid=0;
        return 1;
    }
    int pump(char* html,Surface& surface,reader::Client& client){
        if(native_monotonic_ms()>deadline)return -2;
        for(unsigned budget=0;budget<16;++budget){
            if(stage==Fetch){progress();return 0;}
            if(stage==Size)received={length,unsigned(length&&download.response.media==native_https::Response::Text),unsigned(length&&download.response.media==native_https::Response::Svg)};
            void* parts[]={&load,html,&message,nullptr,&received,asset,&reply,compressed,&load.view};
            unsigned sizes[]={sizeof(load),load.length,sizeof(message),0,sizeof(received),length,sizeof(reply),reply.bytes,sizeof(load.view)};
            unsigned left=sizes[stage]-offset;
            int size=left>IPC_MAX?IPC_MAX:left;
            bool receive=stage==Request||stage==Metadata||stage==Pixels;
            int rc=browser_ipc(pid,receive?IPC_RECV:IPC_SEND,
                static_cast<uint8_t*>(parts[stage])+offset,size);
            if(rc==IPC_AGAIN)return 0;
            if(rc!=size)return -1;
            offset+=size;
            if(offset<sizes[stage])continue;
            offset=0;
            switch(stage){
            case Start: stage=Html;break;
            case Repaint: case Body: case Html: stage=Request;break;
            case Request:
                if(message.kind==Unchanged&&refreshing){
                    refreshing->worker.peer=pid;
                    refreshing->requests=requests;
                    refreshing->nextTick=native_monotonic_ms()+300;
                    pid=0;
                    return 2;
                }
                if(message.kind==Paint||message.kind==SurfaceReady)stage=Metadata;
                else if(message.kind<Style||message.kind>PublicData||++requests>maxResources)return -1;
                else fetch();
                break;
            case Size: stage=length?Body:Request;break;
            case Metadata:
                if(!reply.valid()||reply.columns!=load.view.columns||reply.rows!=load.view.rows)return -1;
                if(message.kind==SurfaceReady)return present(surface,client);
                stage=Pixels;break;
            case Pixels:return present(surface,client);
            case Fetch:return -1;
            }
        }
        return 0;
    }
};
}
