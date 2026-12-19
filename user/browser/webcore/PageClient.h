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
// Origin selection always uses the browser's validated navigation URL.
// The page never supplies an origin alongside a storage update.
struct Origins {
    struct Entry { char host[254]; uint16_t port; Store store; };
    Entry entries[12];
    bool valid() const {
        for(auto& e:entries)if(e.host[253]||!e.store.valid())return false;
        return true;
    }
    Store* find(const char* url,bool create){
        native_https::Url origin;
        if(!origin.parse(url))return nullptr;
        Entry* free=nullptr;
        for(auto& e:entries){
            if(!e.port)free=&e;
            else if(e.port==origin.port&&native_https::equal(e.host,native_length(e.host),origin.host))
                return &e.store;
        }
        if(!create||!free)return nullptr;
        native_copy(free->host,sizeof(free->host),origin.host);
        free->port=origin.port;
        return &free->store;
    }
};
struct Surface {
    Origins session;
    NativeBuffer<uint32_t,width*height> pixels;
    Reply info;
    reader::Session worker;
    uint64_t nextTick;
    unsigned requests;
    bool active;
    PassivePolicy policy;
    unsigned mappedBytes;
    uint16_t clickX,clickY;
    uint8_t keys[64];
    unsigned keyCount;
    void enqueue(uint8_t k){
        if(keyCount<sizeof(keys))keys[keyCount++]=k;
    }
    void clear(reader::Client& client){
        client.retire(worker);
        if(mappedBytes){
            native_platform_call(SYS_PRIVATE_VM,(uintptr_t)pixels.data,mappedBytes,VM_RELEASE);
            pixels={};
            mappedBytes=0;
        }else pixels.reset();
        clickX=clickY=0;
        keyCount=0;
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
    enum Stage { Start, Html, Request, Fetch, Size, Body, Metadata, Pixels, Repaint, ChunkAck };
    unsigned transferred;
    uint32_t ack;
    uint32_t pid;
    Load load;
    Origins* local;
    Reply reply;
    Message message;
    Stage stage;
    unsigned offset,requests,length,changes;
    AssetReply received;
    uint64_t deadline,hardDeadline;
    uint8_t compressed[maxBytes];
    struct Lane {
        char bytes[maxScript+1];
        native_https::Download download;
        void stop(){download.cancel();download.evict();}
    } lanes[2];
    unsigned lane,tag;
    bool ahead,started,deferred;
    Message hint;
    Surface* refreshing;
    PassivePolicy policy;

    void close(reader::Client& client){
        for(auto& stream:lanes)stream.stop();
        ahead=started=deferred=false;
        lane=0;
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
        if(pid||!size||size>maxDocument)return false;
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
        requests=offset=changes=0;
        load={view,unsigned(active),magic,size};
        native_copy(load.url,sizeof(load.url),url);
        native_copy(load.contentPolicy,sizeof(load.contentPolicy),policy.text);
        deadline=native_monotonic_ms()+45000;
        hardDeadline=deadline+75000;
        return true;
    }
    void repaint(Surface& s,Viewport view,const char* url){
        pid=s.worker.peer;
        s.worker={};
        refreshing=&s;
        changes=0;
        load.view=view;
        load.view.clickX=s.clickX;
        load.view.clickY=s.clickY;
        for(unsigned i=0;i<s.keyCount;++i)load.view.keys[i]=s.keys[i];
        s.keyCount=0;
        s.clickX=s.clickY=0;
        native_copy(load.url,sizeof(load.url),url);
        load.allowActive=s.active;
        policy=s.policy;
        stage=Repaint;
        requests=s.requests;
        offset=0;
        deadline=native_monotonic_ms()+(s.info.more?20000:7000);
        hardDeadline=deadline+38000;
    }
    bool beginAsset(unsigned index,const Message& assetRequest){
        using namespace native_https;
        auto& download=lanes[index].download;
        auto& asset=lanes[index].bytes;
        Url origin,target;
        if(assetRequest.url[sizeof(assetRequest.url)-1]||!origin.parse(load.url)||
           !target.parse(assetRequest.url))return false;
        bool same=target.port==origin.port&&equal(target.host,native_length(target.host),origin.host);
        bool style=assetRequest.kind==Style||assetRequest.kind==PublicStyle;
        bool script=assetRequest.kind==PublicScript;
        if(!load.allowActive && ((!style && !script && assetRequest.kind!=Image) ||
            !policy.permits(style,same,target,script)))return false;
        download.publicOnly=!same;
#ifdef WYZAR_ASSET_TEST_PORT
        // Only the temporary test CA and its second fixture listener.
        if(target.literal && target.address==0x0a000202 && target.port==WYZAR_ASSET_TEST_PORT)
            download.publicOnly=false;
#endif
        if(download.publicOnly && target.port!=443)return false;
        download.transport=(script||assetRequest.kind==PublicData||assetRequest.kind==PublicStyle)?&browser_public_data:&browser_resources;
        download.reader_formats=download.subresource=true;
        return download.begin_page(assetRequest.url,asset,(script||assetRequest.kind==Script?maxScript:maxResource)+1,nullptr,0);
    }
    bool fetch(){
        if(message.paired>3 || (message.paired&&message.kind!=Image))return false;
        if(message.paired==1){
            if(ahead||++requests>maxResources)return false;
            hint=message;
            ahead=true;
            // GResolver permits only one active lookup. Resolve the
            // first image before starting the hinted request.
            started=false;
            deferred=true;
            return true;
        }
        length=0;
        received={};
        stage=Size;
        if(message.paired>=2){
            if(!ahead)return false;
            ahead=false;
            if(message.paired==3){
                lanes[1].stop();
                stage=Request;
                return true;
            }
            for(unsigned i=0;i<sizeof(message.url);++i)
                if(message.url[i]!=hint.url[i])return false;
            lane=1;
            if(deferred)started=beginAsset(1,hint);
            deferred=false;
            if(started)stage=Fetch;
        }else{
            if(++requests>maxResources)return false;
            lane=0;
            if(beginAsset(0,message))stage=Fetch;
        }
        return true;
    }
    void offer(){
        auto& download=lanes[lane].download;
        transferred=0;
        received={length,unsigned(length&&download.response.media==native_https::Response::Text),
            unsigned(length&&download.response.media==native_https::Response::Svg),0};
        if(length)offerChunk();
    }
    void offerChunk(){
        static_assert(IPC_RESOURCE_LIMIT==maxResource);
        received.descriptor=0;
        unsigned count=length-transferred;
        if(count>maxResource)count=maxResource;
        auto address=native_platform_call(SYS_PRIVATE_VM,0,count,VM_READ|VM_WRITE);
        if((int64_t)address<=0)return;
        memcpy((void*)address,lanes[lane].bytes+transferred,count);
        IpcResource resource{uint64_t(address),count,++tag};
        if(!browser_ipc(pid,IPC_OFFER_RESOURCE,&resource,sizeof(resource)))received.descriptor=tag;
        else native_platform_call(SYS_PRIVATE_VM,address,count,VM_RELEASE);
    }
    void progress(){
        using namespace native_https;
        auto& download=lanes[lane].download;
        auto& asset=lanes[lane].bytes;
        if(ahead&&deferred&&download.stage!=Download::Dns){
            deferred=false;
            started=beginAsset(1,hint);
        }
        if(ahead&&started&&lanes[1].download.active())lanes[1].download.step();
        // Drain up to four buffered TLS reads. Stop immediately on a
        // would-block or a handshake step so input and paint remain responsive.
        auto initial=download.response.received;
        for(unsigned i=0;i<4&&download.active();++i){
            auto before=download.response.received;
            download.step();
            if(download.response.received<=before)break;
        }
        if(!download.active()||download.response.received>initial){
            uint64_t next=native_monotonic_ms()+20000;
            if(next>deadline)deadline=next<hardDeadline?next:hardDeadline;
        }
        if(download.active())return;
        stage=Size;
        auto& r=download.response;
        if(download.stage!=Download::Complete||(r.content_policy && (message.kind==Script||message.kind==PublicScript||message.kind==PublicData))||
           (message.kind==PublicData&&(!r.publicRead||(r.media!=Response::Json&&r.media!=Response::Text)))||
           ((message.kind==PublicStyle||message.kind==PublicScript)&&!r.publicRead)||
           ((message.kind==Style||message.kind==PublicStyle)&&r.media!=Response::Css)||
           (message.kind==Image&&!r.image()&&r.media!=Response::Svg)||
           ((message.kind==Script||message.kind==PublicScript)&&r.media!=Response::Javascript))return;
        length=r.received;
        if(r.gzip&&!browser_gzip(asset,&length,(message.kind==Script||message.kind==PublicScript?maxScript:maxResource)+1))length=0;
        if(length&&message.kind==Image){
            unsigned char first=asset[0];
            if((r.media==Response::Png&&first!=137)||(r.media==Response::Jpeg&&first!=255)||
                (r.media==Response::WebP&&first!='R'))length=0;
        }
        offer();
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
        unsigned pendingCount=surface.keyCount;
        surface.clear(client);
        if(refreshing==&surface){
            surface.keyCount=pendingCount;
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
            if(stage==Fetch){
                progress();
#ifdef WYZAR_ASSET_TEST_PORT
                if(stage==Size&&length&&!received.descriptor)return -1;
#endif
                return 0;
            }

            void* parts[]={&load,html,&message,nullptr,&received,lanes[lane].bytes,&reply,compressed,&load.view,&ack};
            unsigned sizes[]={sizeof(load),load.length,sizeof(message),0,sizeof(received),length,sizeof(reply),reply.bytes,sizeof(load.view),sizeof(ack)};
            unsigned left=sizes[stage]-offset;
            int size=left>IPC_MAX?IPC_MAX:left;
            bool receive=stage==ChunkAck||stage==Request||stage==Metadata||stage==Pixels;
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
                if(ahead&&(message.kind!=Image||message.paired==1))return -1;
                if(message.kind==LocalStore||message.kind==SessionStore){
                    if(!load.allowActive||!local||++changes>256)return -1;
                    Store next{};
                    memcpy(&next,message.url,sizeof(next));
                    if(!next.valid())return -1;
                    auto& origins=message.kind==LocalStore?*local:surface.session;
                    if(auto* out=origins.find(load.url,next.count!=0))*out=next;
                    break;
                }
                if((message.kind==FormGet||message.kind==FormPost) && refreshing){
                    bool gesture=load.view.clickX;
                    for(auto k:load.view.keys)if(k==13)gesture=true;
                    native_https::Url from,to;
                    if(!gesture||!load.allowActive||message.url[sizeof(message.url)-1]||
                       !from.parse(load.url)||!to.parse(message.url)||from.port!=to.port||
                       !native_https::equal(to.host,native_length(to.host),from.host))return -1;
                    if(message.kind==FormPost){
                        if(message.body[sizeof(message.body)-1])return -1;
                        for(auto c:message.body)if(c&&(c<33||c>126))return -1;
                    }
                    return 3;
                }
                if(message.kind==Unchanged&&refreshing){
                    refreshing->worker.peer=pid;
                    refreshing->requests=requests;
                    refreshing->nextTick=native_monotonic_ms()+300;
                    pid=0;
                    return 2;
                }
                if(message.kind==Paint||message.kind==SurfaceReady)stage=Metadata;
                else if(message.kind<Style||message.kind>PublicScript||!fetch())return -1;
                break;
            case Size:
                if(length&&!received.descriptor){offset=transferred;stage=Body;}
                else stage=length&&length-transferred>maxResource?ChunkAck:Request;
                break;
            case ChunkAck:
                if(ack!=received.descriptor)return -1;
                transferred+=maxResource;
                offerChunk();
#ifdef WYZAR_ASSET_TEST_PORT
                if(!received.descriptor)return -1;
#endif
                stage=Size;
                break;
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
