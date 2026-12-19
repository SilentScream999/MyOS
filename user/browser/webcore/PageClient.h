#pragma once
#include "PageWire.h"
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
    void clear(reader::Client& client){
        client.retire(worker);
        pixels.reset();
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
    uint64_t deadline;
    uint8_t compressed[maxBytes];
    char asset[maxResource+1];
    native_https::Download download;
    Surface* refreshing;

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
    bool start(const char* url,unsigned size,Viewport view,bool active){
        if(pid||!size||size>512*1024)return false;
        unsigned slots=0;
        for(auto p:reader::Client::retired)if(!p)++slots;
        if(slots<7)return false;
        auto child=browser_spawn("/share/system/webcore-page.elf");
        if(child<=0||child>UINT32_MAX)return false;
        pid=child;
        stage=Start;
        requests=offset=0;
        load={view,unsigned(active),magic,size};
        native_copy(load.url,sizeof(load.url),url);
        deadline=native_monotonic_ms()+45000;
        return true;
    }
    void repaint(Surface& s,Viewport view,const char* url){
        pid=s.worker.peer;
        s.worker={};
        refreshing=&s;
        load.view=view;
        native_copy(load.url,sizeof(load.url),url);
        load.allowActive=s.active;
        stage=Repaint;
        requests=s.requests;
        offset=0;
        deadline=native_monotonic_ms()+7000;
    }
    void fetch(){
        using namespace native_https;
        length=0;
        stage=Size;
        Url origin,target;
        if(!load.allowActive||message.url[sizeof(message.url)-1]||!origin.parse(load.url)||
           !target.parse(message.url))return;
        bool same=target.port==origin.port&&equal(target.host,native_length(target.host),origin.host);
        download.publicOnly=!same;
#ifdef WYZAR_ASSET_TEST_PORT
        // Only the temporary test CA and its second fixture listener.
        if(target.literal && target.address==0x0a000202 && target.port==WYZAR_ASSET_TEST_PORT)
            download.publicOnly=false;
#endif
        if(download.publicOnly && target.port!=443)return;
        download.transport=message.kind==Json?&browser_json:&browser_resources;
        download.reader_formats=download.subresource=true;
        if(download.begin_page(message.url,asset,sizeof(asset),nullptr,0))stage=Fetch;
    }
    void progress(){
        using namespace native_https;
        download.step();
        if(download.active())return;
        stage=Size;
        auto& r=download.response;
        if(download.stage!=Download::Complete||r.content_policy||
           (message.kind==Json&&(!r.publicRead||r.media!=Response::Json))||
           (message.kind==Style&&r.media!=Response::Css)||
           (message.kind==Image&&!r.image())||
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
        if(!next.ensure(bytes/4,false)||
            uncompress(reinterpret_cast<unsigned char*>(next.data),&bytes,compressed,reply.bytes)
            ||bytes!=reply.rows*reply.columns*4){next.reset();return -1;}
        surface.clear(client);
        surface.pixels=next;
        surface.info=reply;
        surface.worker.peer=pid;
        surface.active=load.allowActive;
        surface.requests=requests;
        surface.nextTick=native_monotonic_ms()+200;
        pid=0;
        return 1;
    }
    int pump(char* html,Surface& surface,reader::Client& client){
        if(native_monotonic_ms()>deadline)return -1;
        for(unsigned budget=0;budget<16;++budget){
            if(stage==Fetch){progress();return 0;}
            void* parts[]={&load,html,&message,nullptr,&length,asset,&reply,compressed,&load.view};
            unsigned sizes[]={sizeof(load),load.length,sizeof(message),0,sizeof(length),length,sizeof(reply),reply.bytes,sizeof(load.view)};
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
                if(message.kind==Paint)stage=Metadata;
                else if(message.kind<Style||message.kind>Json||++requests>maxResources)return -1;
                else fetch();
                break;
            case Size: stage=length?Body:Request;break;
            case Metadata:
                if(!reply.valid()||reply.columns!=load.view.columns||reply.rows!=load.view.rows)return -1;
                stage=Pixels;break;
            case Pixels:return present(surface,client);
            case Fetch:return -1;
            }
        }
        return 0;
    }
};
}
