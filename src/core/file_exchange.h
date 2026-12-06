#ifndef WYZAR_FILE_EXCHANGE_H
#define WYZAR_FILE_EXCHANGE_H
#include "file_exchange_protocol.h"
// Called under the desktop/kernel gate. The allocator is injected for host
// tests. Offers are referenced by readers, so publishing another clipboard or
// closing its source cannot invalidate an in-progress import/transfer.
struct FileExchange {
    void* (*allocate)(uint64_t);
    void (*deallocate)(void*);
    struct Offer {
        uint64_t id,bytes;unsigned count,written,remaining,refs;bool move,claimed,is_drag;
        int source;
        char (*paths())[256]{return reinterpret_cast<char(*)[256]>(this+1);}
    };
    struct Client {bool used=false,enabled=false;int window=-1;Offer *stage=nullptr,*read=nullptr,*drop=nullptr;
        int x=0,y=0;unsigned mods=0;};
    Client clients[64]{};
    Offer *clipboard=nullptr,*drag=nullptr;
    uint64_t serial=0,changes=0,bytes=0;
    int target=-1,hover_x=0,hover_y=0;unsigned hover_mods=0,feedback_mode=0,preview_count=0;
    static constexpr uint64_t budget=32ull*1024*1024;
    Client* find(int window,bool create=false){
        for(auto& c:clients)if(c.used&&c.window==window)return &c;
        if(create)for(auto& c:clients)if(!c.used){c={};c.used=true;c.window=window;return &c;}
        return nullptr;
    }
    void release(Offer*& p){if(!p)return;Offer* old=p;p=nullptr;if(!--old->refs){bytes-=old->bytes;deallocate(old);}}
    void release_read(Client& c){if(c.read&&c.read->move)c.read->claimed=false;release(c.read);}
    void clear_clipboard(){release(clipboard);}
    void cancel_drag(){release(drag);target=-1;preview_count=feedback_mode=0;}
    void close(int window){
        if(drag&&drag->source==window)cancel_drag();if(target==window)target=-1;
        if(auto* c=find(window)){release(c->stage);release_read(*c);release(c->drop);*c={};}
    }
    static bool path_valid(const char* p){
        if(p[0]!='/'||!p[1])return false;
        unsigned start=1;
        for(unsigned i=1;i<256;++i){unsigned ch=(unsigned char)p[i];
            if(!ch||ch=='/'){
                unsigned n=i-start;if(!n||(n==1&&p[start]=='.')||(n==2&&p[start]=='.'&&p[start+1]=='.'))return false;
                if(!ch)return true;start=i+1;
            }else if(ch<32||ch==127)return false;
        }return false;
    }
    void describe(Offer* p,FileExchangeInfo& out){
        out.id=p?p->id:0;out.count=p?p->count:0;out.remaining=p?p->remaining:0;out.move=p&&p->move;out.busy=p&&p->claimed;
        if(p)for(unsigned i=0;i<p->count;++i)if(p->paths()[i][0]){for(unsigned j=0;j<256;++j)out.first[j]=p->paths()[i][j];break;}
    }
    // Hit testing stays in the WM. Release hands the offer to one receiver,
    // outside the lossy input queue; taking it twice cannot repeat the drop.
    void pointer(int window,int x,int y,unsigned mods,bool released){
        if(!drag)return;auto* c=find(window);int previous_target=target;target=c&&c->enabled&&!c->drop?window:-1;
        if(target!=previous_target||mods!=hover_mods)feedback_mode=0;
        hover_x=x;hover_y=y;hover_mods=mods;
        if(released){
            if(target>=0){c->drop=drag;drag=nullptr;c->x=x;c->y=y;c->mods=mods;}
            else release(drag);
            target=-1;preview_count=feedback_mode=0;
        }
    }
    int64_t call(int window,unsigned action,FileExchangeRequest& r){
        auto* c=find(window,true);if(!c)return -1;
        switch(action){
        case FX_INFO:
            r.info={};describe(clipboard,r.info);r.info.changes=changes;r.info.drop=c->drop!=nullptr;
            if(drag){r.info.drag_id=drag->id;r.info.drag_count=drag->count;r.info.source=drag->source;
                r.info.target=target;r.info.x=hover_x;r.info.y=hover_y;r.info.mods=hover_mods;
                if(target==window){r.info.first[0]=0;for(unsigned i=0;i<256;++i)r.info.first[i]=drag->paths()[0][i];}}
            return 0;
        case FX_BEGIN:{
            if(!r.count||r.count>FILE_EXCHANGE_MAX||r.move>1)return -1;
            uint64_t need=sizeof(Offer)+(uint64_t)r.count*256;
            if(need>budget-bytes)return -1;
            auto* p=(Offer*)allocate(need);if(!p)return -1;
            // No need to touch the payload until each bounded WRITE arrives.
            *p={++serial,need,r.count,0,r.count,1,r.move!=0,false,false,window};bytes+=need;
            release(c->stage);c->stage=p;r.token=p->id;return 0;
        }
        case FX_WRITE:{
            auto* p=c->stage;if(!p||p->id!=r.token||r.index!=p->written||!r.count||r.count>FILE_EXCHANGE_CHUNK||r.count>p->count-p->written)return -1;
            for(unsigned i=0;i<r.count;++i)if(!path_valid(r.paths[i]))return -1;
            for(unsigned i=0;i<r.count;++i)for(unsigned j=0;j<256;++j)p->paths()[p->written+i][j]=r.paths[i][j];
            p->written+=r.count;return 0;
        }
        case FX_PUBLISH:case FX_DRAG:{
            auto* p=c->stage;if(!p||p->id!=r.token||p->written!=p->count)return -1;
            if(action==FX_PUBLISH){release(clipboard);clipboard=p;}
            else {if(drag)return -1;p->is_drag=true;drag=p;target=-1;feedback_mode=0;preview_count=p->count;}
            c->stage=nullptr;return 0;
        }
        case FX_ABORT:release(c->stage);return 0;
        case FX_ACQUIRE:case FX_TAKE_DROP:{
            auto* p=action==FX_ACQUIRE?clipboard:c->drop;
            if(!p||!p->remaining||c->read||(p->move&&p->claimed))return -1;
            c->read=p;++p->refs;if(p->move)p->claimed=true;
            r.info={};describe(p,r.info);r.token=p->id;
            if(action==FX_TAKE_DROP){r.info.x=c->x;r.info.y=c->y;r.info.mods=c->mods;release(c->drop);}
            return 0;
        }
        case FX_READ:{
            auto* p=c->read;if(!p||p->id!=r.token||r.index>p->count||r.count>FILE_EXCHANGE_CHUNK||r.count>p->count-r.index)return -1;
            for(unsigned i=0;i<r.count;++i)for(unsigned j=0;j<256;++j)r.paths[i][j]=p->paths()[r.index+i][j];return 0;
        }
        case FX_RELEASE:release_read(*c);return 0;
        case FX_CONSUME:{
            auto* p=c->read;if(!p||p->id!=r.token||r.index>=p->count)return -1;
            // An explicit move can consume a drag offer initially uploaded as
            // copy. Clipboard readers may consume only an exclusive cut lease.
            if(!p->move&&!p->is_drag)return -1;
            if(p->paths()[r.index][0]){p->paths()[r.index][0]=0;--p->remaining;++changes;}
            if(!p->remaining&&p==clipboard)release(clipboard);return 0;
        }
        case FX_TARGET:c->enabled=r.enabled!=0;if(!c->enabled&&target==window)target=-1;return 0;
        case FX_CANCEL_DRAG:if(drag&&drag->source==window)cancel_drag();release(c->stage);return 0;
        case FX_CHANGED:++changes;return 0;
        case FX_REJECT_DROP:release(c->drop);return 0;
        case FX_FEEDBACK:if(!drag||drag->id!=r.token||target!=window)return -1;feedback_mode=r.enabled?(r.move?2:1):0;return 0;
        default:return -1;
        }
    }
};
#endif
