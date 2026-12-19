#pragma once
#include "PageWire.h"
#include "user/native_memory.h"
#include "user/browser/content_client.h"

extern "C" int uncompress(unsigned char*,unsigned long*,const unsigned char*,unsigned long);

namespace WebFrame {
struct Surface {
    NativeBuffer<uint32_t,width*height> pixels;
    Reply info;
    void clear(){pixels.reset();info={};}
    int hit(int x,int y) const {
        for(unsigned i=0;i<info.count;++i){
            const auto& link=info.links[i];
            if(x>=link.left&&x<link.right&&y>=link.top&&y<link.bottom)return i+1;
        }
        return -1;
    }
};

struct Client {
    uint32_t pid;
    Load load;
    Reply reply;
    unsigned stage,offset;
    uint64_t deadline;
    uint8_t compressed[maxBytes];
    void close(reader::Client& client){
        if(pid){
            reader::Session session{pid};
            client.retire(session);
            pid=0;
        }
    }
    bool start(const char* url,unsigned length){
        if(pid||!length||length>512*1024)return false;
        unsigned slots=0;
        for(auto p:reader::Client::retired)if(!p)++slots;
        if(slots<7)return false;
        auto child=browser_spawn("/share/system/webcore-page.elf");
        if(child<=0||child>UINT32_MAX)return false;
        pid=child;
        stage=offset=0;
        load={magic,length};
        native_copy(load.url,sizeof(load.url),url);
        deadline=native_monotonic_ms()+18000;
        return true;
    }
    int pump(char* html,Surface& surface){
        if(native_monotonic_ms()>deadline)return -1;
        for(unsigned budget=0;budget<16;++budget){
            void* parts[]={&load,html,&reply,compressed};
            unsigned sizes[]={sizeof(load),load.length,sizeof(reply),reply.bytes};
            unsigned left=sizes[stage]-offset;
            int size=left>IPC_MAX?IPC_MAX:left;
            int rc=browser_ipc(pid,stage<2?IPC_SEND:IPC_RECV,
                static_cast<uint8_t*>(parts[stage])+offset,size);
            if(rc==IPC_AGAIN)return 0;
            if(rc!=size)return -1;
            offset+=size;
            if(offset<sizes[stage])continue;
            offset=0;
            if(stage==2&&!reply.valid())return -1;
            if(++stage==4){
                NativeBuffer<uint32_t,width*height> next;
                unsigned long bytes=reply.rows*width*4;
                if(!next.ensure(bytes/4,false)||
                    uncompress(reinterpret_cast<unsigned char*>(next.data),&bytes,compressed,reply.bytes)
                    ||bytes!=reply.rows*width*4){next.reset();return -1;}
                surface.clear();
                surface.pixels=next;
                surface.info=reply;
                return 1;
            }
        }
        return 0;
    }
};
}
