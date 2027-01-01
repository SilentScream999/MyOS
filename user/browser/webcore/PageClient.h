#pragma once
#include "PageWire.h"
#include "PassivePolicy.h"
#include "src/core/vm_abi.h"
#include "user/native_memory.h"
#include "user/browser/ipc.h"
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
struct Worker { uint32_t peer; };
struct Workers {
    static inline uint32_t retired[24];
    void reap(){
        for(auto& pid:retired){
            uint64_t status;
            if(pid&&native_platform_call(212,pid,(uintptr_t)&status,0)!=0)pid=0;
        }
    }
    void retire(Worker& worker){
        if(!worker.peer)return;
        browser_ipc(worker.peer,IPC_CLOSE,nullptr,0);
        for(auto& pid:retired)if(!pid){pid=worker.peer;break;}
        worker={};
    }
};
struct Surface {
    Origins session;
    NativeBuffer<uint32_t,width*height> pixels;
    Reply info;
    Worker worker;
    uint64_t nextTick;
    // Input paints run with zero network budget. Carry a single activation
    // to the following stationary turns of this same document.
    uint64_t postUntil{};
    unsigned requests,quietFrames;
    SheetBudget sheets;
    ScriptBudget bundleBudget{};
    bool active,rateLimited,initialSearch,streaming;
    PassivePolicy policy;
    unsigned mappedBytes;
    uint16_t clickX,clickY;
    struct PointerState {
        int16_t x,y;
        bool held,released;
    } pointer;
    uint8_t keys[64];
    unsigned keyCount;
    TypedQuery typed{};
    void enqueue(uint8_t k){
        if(keyCount<sizeof(keys))keys[keyCount++]=k;
    }
    void clear(Workers& client){
        client.retire(worker);
        if(mappedBytes){
            native_platform_call(SYS_PRIVATE_VM,(uintptr_t)pixels.data,mappedBytes,VM_RELEASE);
            pixels={};
            mappedBytes=0;
        }else pixels.reset();
        clickX=clickY=0;
        pointer={};
        keyCount=0;
        info={};
        typed={};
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
    enum Stage { Start, Html, Request, Fetch, Size, Body, Metadata, Pixels, Repaint, ChunkAck, Upload, AudioBody, AudioReply };
    PostInfo post{};
    const char* postFailure=nullptr;
    char upload[maxPost];
    // Window-local diagnostics retain no URL paths, queries, bodies or cookies.
    struct RequestInfo {
        char host[254];
        unsigned kind,status,bytes;
        bool reused;
        char reason[80];
    };
    static constexpr unsigned logSize=32;
    RequestInfo log[logSize];
    unsigned cursor,entries;
    FrameSample performance{},performancePeak{};
    unsigned performanceSerial{},changedFrames{},changedFps{};
    uint64_t fpsStart{};
    void observedFrame(){
        auto now=native_monotonic_ms();
        ++changedFrames;
        if(!fpsStart)fpsStart=now;
        if(now-fpsStart>=1000){
            changedFps=unsigned(changedFrames*10000ull/(now-fpsStart));
            changedFrames=0;fpsStart=now;
        }
    }
    static constexpr unsigned consoleSize=48;
    ConsoleLine console[consoleSize];
    unsigned consoleCursor,consoleCount,consoleSerial;
    RequestInfo* record(const char* address,unsigned kind,unsigned status,unsigned bytes,bool reused=false,const char* reason=""){
        native_https::Url target;
        if(!target.parse(address))return nullptr;
        auto& item=log[cursor];
        native_copy(item.host,sizeof(item.host),target.host);
        item.kind=kind;item.status=status;item.bytes=bytes;item.reused=reused;
        native_copy(item.reason,sizeof(item.reason),reason);
        cursor=(cursor+1)%logSize;
        if(entries<logSize)++entries;
        return &item;
    }
    static inline int16_t audioInput[maxAudioPacket/2];
    AudioPacketInfo audioPacket{};
    int64_t audioResult=0;
    uint32_t audioPeer=0,audioSource=0;
    bool audioClosing=false;
    void closeAudio(){
        if(!audioPeer)return;
        audioClosing=true;
        if((int64_t)native_platform_call(224,10,0,0)!=-2){audioPeer=audioSource=0;audioClosing=false;}
    }
    int64_t serviceAudio(){
        if(audioPacket.operation==0){
            if(audioPeer==pid&&audioSource==audioPacket.source)closeAudio();
            return 0;
        }
        if(audioPacket.operation==2){
            return audioPeer==pid&&audioSource==audioPacket.source&&!audioClosing
                ?(int64_t)native_platform_call(224,15,1,0):-1;
        }
        if(audioPacket.operation==4){
            return audioPeer==pid&&audioSource==audioPacket.source&&!audioClosing
                ?(int64_t)native_platform_call(224,16,0,0):-1;
        }
        if(audioClosing)return 0;
        if(audioPeer&&(audioPeer!=pid||audioSource!=audioPacket.source))return -1;
        if(!audioPeer){
            auto result=(int64_t)native_platform_call(224,7,0,48000);
            if(result==-2)return 0;
            if(result<=0)return -1;
            audioPeer=pid;audioSource=audioPacket.source;
            if(result!=48000){closeAudio();return -1;}
        }
        auto result=(int64_t)native_platform_call(224,13,(uintptr_t)audioInput,audioPacket.bytes);
        if(result==-2)return 0;
        if(result<0||uint64_t(result)>audioPacket.bytes||(result&3)){closeAudio();return -1;}
        return result;
    }
    unsigned transferred;
    uint32_t ack;
    uint32_t pid;
    Load load;
    Origins* local;
    Reply reply;
    Message message;
    Stage stage;
    unsigned offset,requests,length,changes;
    SheetBudget sheets;
    ScriptBudget bundleBudget{};
    AssetReply received;
    uint64_t deadline,hardDeadline;
    // One foreground transfer per window. Keep the zero-filled scratch
    // buffers in BSS, separate from the initialized TLS state.
    static_assert(maxBytes>maxDocument && maxBytes>maxScript);
    // Frame receipt, top-level decoding and asset receipt are mutually exclusive.
    static inline uint8_t compressed[maxBytes];
    static inline char assets[2][maxScript+1];
    NativeBuffer<char,maxBundle+1> expanded;
    char* payload(){return expanded.data?expanded.data:assetBuffer(lane);}

    static inline char dataAssets[maxDataStreams][maxResource+1];
    static char* assetBuffer(unsigned i){return i<2?assets[i]:dataAssets[i-2];}
    struct Lane {
        native_https::Download download;
        Client* owner{};
        char assetURL[sizeof(Message::url)]{};
        unsigned assetKind{},stillHeld{};
        char assetOrigin[sizeof(Message::body)]{};
        bool assetPending{};
        uint64_t assetSlice{};
        char* bytes{};
        unsigned filled{};
        bool binary{};
        unsigned streamIndex{};
        bool logged{},streamActive{};
        Message streamRequest{};
        void stop(){download.cancel();download.evict();assetPending=streamActive=false;stillHeld=0;assetURL[0]=0;}
    } lanes[2+maxDataStreams];
    unsigned lane,aheadLane=1,tag,scrollHint;
    static bool deferredAsset(unsigned kind){return kind==Image||kind==Style||kind==PublicStyle;}
    static bool sameAsset(const Lane& lane,const Message& message){
        if(lane.assetKind!=message.kind)return false;
        if(!native_https::equalBytes(lane.assetURL,native_length(lane.assetURL),message.url))return false;
        for(unsigned i=0;i<sizeof(message.body);++i)
            if(lane.assetOrigin[i]!=message.body[i])return false;
        return true;
    }
    bool ahead,started,deferred,initialScriptPair=false;
    Message hint;
    bool documentReply=false;
    static inline char documentChunk[documentSlice];
    unsigned (*readDocument)(uint32_t,char*,unsigned,unsigned*)=nullptr;
    Surface* refreshing;
    PassivePolicy policy;

    // Keep only authenticated, idle asset streams between batches of the
    // same worker. Navigation can take a matching stream before closing
    // the worker; closing otherwise releases every slot.
    uint32_t pooledPeer=0;
    void releaseAssets(){
        for(auto& stream:lanes)stream.stop();
        pooledPeer=0;
    }
    void borrowNavigation(native_https::Download& navigation){
        if(!navigation.pooled.stream)return;
        auto& first=lanes[0].download;
        first.evict();
        first.transport=&browser_resources;
        first.publicOnly=false;
        first.pooled=navigation.pooled;
        navigation.pooled={};
    }
    void returnNavigation(const char* address,native_https::Download& navigation){
        native_https::Url target;
        if(!target.parse(address))return;
        for(auto& lane:lanes){
            auto& idle=lane.download.pooled;
            if(!idle.stream||idle.port!=target.port||
                !native_https::equal(idle.host,native_length(idle.host),target.host))continue;
            navigation.evict();
            navigation.pooled=idle;idle={};
            return;
        }
    }
    void expireAssets(){
        if(audioClosing)closeAudio();
        if(!pooledPeer)return;
        auto now=native_monotonic_ms();
        for(unsigned i=0;i<2+maxDataStreams;++i){
            auto& lane=lanes[i];
            // Keep the TCP window moving while the worker lays out or paints.
            // One step consumes at most four 16 KiB records into this bounded slot.
            if(lane.streamActive&&lane.download.active()&&maxResource-lane.filled>=65536)
                lane.download.step();
            if(lane.assetPending&&lane.download.active())drainBuffered(lane.download);
            lane.download.expire(now);
        }
        bool retained=false;
        for(const auto& lane:lanes)retained|=bool(lane.download.pooled.stream)||lane.assetPending||lane.streamActive;
        if(!retained)pooledPeer=0;
    }
    void close(Workers& client,const Surface* next=nullptr){
        expanded.reset();
        if(!next||next->worker.peer!=audioPeer)closeAudio();
        if(!pid&&next&&next->worker.peer&&!ahead){
            pooledPeer=next->worker.peer;
            for(auto& lane:lanes)
                if(!lane.assetPending && !lane.streamActive)lane.download.cancel();
        }else releaseAssets();
        ahead=started=deferred=initialScriptPair=false;
        lane=0;
        if(pid){
            Worker session{pid};
            client.retire(session);
            pid=0;
        }
        refreshing=nullptr;
        if(post.size)memset(upload,0,sizeof(upload));
        post={};
    }
    bool start(const char* url,unsigned size,Viewport view,const native_https::Response& response){
        bool active=!response.content_policy;
        policy.captureDocument(response);
        if(pid||!size||size>maxDocument)return false;
        unsigned slots=0;
        for(auto p:Workers::retired)if(!p)++slots;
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
        sheets={};bundleBudget={};
        load={view,unsigned(active),magic,size};
        load.rateLimited=response.status==429;
        native_copy(load.url,sizeof(load.url),url);
        native_copy(load.contentPolicy,sizeof(load.contentPolicy),policy.text);
        // The broker already denies all network images for policy lists.
        // Apply that restriction in WebCore too, before a deferred image
        // can occupy the queue ahead of a parser-blocking head script.
        // Preserve the server policies as separate, complete list entries.
        if(policy.multiple){
            constexpr char imagePolicy[]=",img-src data: blob:";
            unsigned used=native_length(load.contentPolicy);
            if(used<=sizeof(load.contentPolicy)-sizeof(imagePolicy))
                memcpy(load.contentPolicy+used,imagePolicy,sizeof(imagePolicy));
        }
        deadline=native_monotonic_ms()+45000;
        hardDeadline=deadline+75000;
        return true;
    }
    void repaint(Surface& s,Viewport view,const char* url){
        if(pooledPeer!=s.worker.peer)releaseAssets();
        pooledPeer=s.worker.peer;
        pid=s.worker.peer;
        s.worker={};
        refreshing=&s;
        changes=0;
        load.view=view;
        load.view.clickX=s.clickX;
        load.view.clickY=s.clickY;
        load.view.released=s.pointer.released;
        bool activate=load.view.clickX||load.view.released;
        load.view.releaseX=s.pointer.x;
        load.view.releaseY=s.pointer.y;
        s.pointer.released=false;
        for(unsigned i=0;i<s.keyCount;++i)load.view.keys[i]=s.keys[i];
        for(auto key:load.view.keys)if(key==13)activate=true;
        if(activate&&s.rateLimited)s.postUntil=native_monotonic_ms()+10000;
        s.keyCount=0;
        s.clickX=s.clickY=0;
        native_copy(load.url,sizeof(load.url),url);
        load.allowActive=s.active;
        load.rateLimited=s.rateLimited;
        load.streaming=s.streaming;
        load.search=s.initialSearch;
        policy=s.policy;
        load.boundedScripts=policy.grants.count!=0;
        if(load.view.clickX)s.typed={};
        native_https::Url source;
        if(policy.multiple&&policy.grants.booted&&!policy.blockScripts&&!load.rateLimited&&
           !load.allowActive&&!load.streaming&&source.parse(load.url)&&source.port==443&&
           native_https::equalBytes(source.host,native_length(source.host),"www.youtube.com")){
            for(auto c:load.view.keys){
                if(!c)break;
                if(c==13){
                    if(!s.typed.invalid&&s.typed.size)native_copy(load.view.typed,sizeof(load.view.typed),s.typed.data);
                    break;
                }
                s.typed.key(c);
            }
        }
        scrollHint=0;
        stage=Repaint;
        requests=s.requests;
        sheets=s.sheets;bundleBudget=s.bundleBudget;
        offset=0;
        // A completed resource queue does not mean a child is interactive.
        // A verification frame can still be compiling scripts on its next
        // foreground turn. Use the kernel turn allowance, keeping
        // the existing absolute cap even if no messages arrive.
        auto now=native_monotonic_ms();
        hardDeadline=now+(s.info.more?58000:45000);
        deadline=now+(s.info.more?20000:IPC_WEBCORE_TURN_MS);
    }
    static bool imageRedirect(void* context,const native_https::Url& target){
        auto& client=*static_cast<Lane*>(context)->owner;
        bool port=target.port==443;
#ifdef WYZAR_ASSET_TEST_PORT
        port|=target.literal&&target.address==0x0a000202&&target.port==WYZAR_ASSET_TEST_PORT;
#endif
        if(!port)return false;
        native_https::Url origin;
        if(!origin.parse(client.load.url))return false;
        bool same=origin.port==target.port&&native_https::equal(target.host,native_length(target.host),origin.host);
        return client.load.allowActive || client.policy.recoveredImage(target) ||
            client.policy.permits(false,same,target);
    }
    static bool mediaRedirect(void* context,const native_https::Url& target){
        auto& state=*static_cast<Lane*>(context);
        native_https::Url from;
        return from.parse(state.assetURL)&&from.port==target.port
            &&native_https::equal(from.host,native_length(from.host),target.host);
    }
    bool beginAsset(unsigned index,const Message& assetRequest){
        using namespace native_https;
        postFailure=nullptr;
        auto& download=lanes[index].download;
        auto* asset=assetBuffer(index);
        Url origin,target;
        if(assetRequest.url[sizeof(assetRequest.url)-1]||!origin.parse(load.url)||
           !target.parse(assetRequest.url))return false;
        bool same=target.port==origin.port&&equal(target.host,native_length(target.host),origin.host);
        bool style=isSheet(assetRequest.kind);
        bool script=assetRequest.kind==PublicScript||assetRequest.kind==Script;
        bool frame=assetRequest.kind==FrameDocument;
        bool icon=assetRequest.kind==PublicData && !same && policy.multiple && !policy.blockScripts &&
            policy.grants.booted && !load.allowActive && !load.rateLimited && !load.streaming &&
            origin.port==443 && equalBytes(origin.host,native_length(origin.host),"www.youtube.com") &&
            iconURL(assetRequest.url) && !assetRequest.body[sizeof(assetRequest.body)-1] &&
            equalBytes(assetRequest.body,native_length(assetRequest.body),"https://www.youtube.com");
        if(icon){
            if(policy.grants.icons>=iconStarts){postFailure="Icon request limit";return false;}
            ++policy.grants.icons;
        }
        // Public shell tests never request streams or submit page data.
        if(equal(origin.host,native_length(origin.host),"www.youtube.com")&&
           (mediaRequest(assetRequest.kind)||(assetRequest.kind==PublicData&&!icon)||
            assetRequest.kind==SameOriginData||assetRequest.kind==DataPost)){
            postFailure="Media-free shell probe";return false;
        }
        const bool granted=assetRequest.kind==Script&&same&&!load.allowActive&&policy.multiple&&
            !policy.blockScripts&&bundleBudget.available(true)&&policy.grants.take(assetRequest.url);
        bool listStyle=style&&(policy.listSheet(same,target)||
            (same&&policy.multiple&&!policy.blockScripts&&policy.grants.isStyle(assetRequest.url)));
        const bool thumb=assetRequest.kind==Image&&policy.multiple&&!policy.blockScripts&&
            !load.allowActive&&!same&&policy.grants.thumbnail(assetRequest.url);
        bool recoveredImage=assetRequest.kind==Image && policy.recoveredImage(target);
        if(mediaRequest(assetRequest.kind)){
            if((!load.allowActive&&!policy.text[0])||(policy.text[0]&&!policy.permits(false,same,target,false,false,true))){postFailure="CSP media source restriction";return false;}
        }else if(frame){
            if(policy.blockScripts||(!load.allowActive&&!policy.permits(false,same,target,false,true))){postFailure="CSP source restriction";return false;}
        }else if(!load.allowActive && !recoveredImage && !icon && !thumb && !listStyle && !granted && ((!style && !script && assetRequest.kind!=Image) ||
            !policy.permits(style,same,target,script))){postFailure="CSP source restriction";return false;}
        auto& assetState=lanes[index];
        if(deferredAsset(assetRequest.kind)&&assetState.assetPending&&sameAsset(assetState,assetRequest)){
            assetState.assetSlice=native_monotonic_ms()+40;
            return true;
        }
        if(assetState.assetPending)assetState.stop();
        if(deferredAsset(assetRequest.kind)&&++requests>maxRequests)return false;
        assetState.stillHeld=0;
        if(thumb){
            if(!policy.grants.startStill(assetRequest.url)){postFailure="Thumbnail request limit";return false;}
            assetState.stillHeld=ScriptGrants::stillLimit(assetRequest.url);
        }
        if(style&&!sheets.available()){postFailure="Page CSS limit";return false;}
        // A public asset must never inherit a connection opened under
        // the less restrictive same-origin address policy.
        if(assetRequest.kind==SameOriginData&&(!same||!load.allowActive||policy.blockScripts))return false;
        bool posting=assetRequest.kind==DataPost;
        if(posting){
            if(!same||!refreshing||!load.rateLimited||!load.allowActive||policy.blockScripts||
               !refreshing->postUntil||native_monotonic_ms()>refreshing->postUntil){
                postFailure=same&&refreshing&&load.allowActive&&!policy.blockScripts?"No recent input":"POST policy";
                return false;
            }
            bool accepted=false;
            const char* types[]={"application/json","application/octet-stream","application/x-protobuf",
                    "application/x-protobuffer","application/x-www-form-urlencoded",
                    "application/x-www-form-urlencoded;charset=utf-8","text/plain","text/plain;charset=utf-8"};
            for(auto type:types)
                if(equal(post.type,native_length(post.type),type))accepted=true;
            if(!accepted){postFailure="POST content type";return false;}
            refreshing->postUntil=0;
        }
        // Even same-host images restored without scripts must pass the
        // public-address check after DNS and must not reuse private sockets.
        bool publicOnly=granted||!same||posting||recoveredImage||listStyle;
        if(download.publicOnly!=publicOnly)download.evict();
        download.publicOnly=publicOnly;
#ifdef WYZAR_ASSET_TEST_PORT
        // Only the temporary test CA and its second fixture listener.
        if(target.literal && target.address==0x0a000202 && (target.port==WYZAR_ASSET_TEST_PORT||(posting&&same)))
            download.publicOnly=false;
#endif
        if(download.publicOnly && target.port!=443)return false;
        download.corsOrigin[0]=0;
        if(assetRequest.kind==PublicData||assetRequest.kind==MediaCorsData||assetRequest.kind==PublicScript||assetRequest.kind==PublicStyle){
            char expected[280];
            unsigned n=origin.port==443?wyzar_tls_snprintf(expected,sizeof(expected),"https://%s",origin.host):
                wyzar_tls_snprintf(expected,sizeof(expected),"https://%s:%u",origin.host,unsigned(origin.port));
            if(n>=sizeof(expected)||assetRequest.body[sizeof(assetRequest.body)-1])return false;
            if(!native_https::equal(assetRequest.body,native_length(assetRequest.body),"null")&&
               !native_https::equal(assetRequest.body,native_length(assetRequest.body),expected))return false;
            native_copy(download.corsOrigin,sizeof(download.corsOrigin),assetRequest.body);
        }
        download.upload={};
        if(posting)download.upload={upload,post.size,post.type,browser_post_headers};
        bool sendOrigin=frame&&same&&load.rateLimited&&assetRequest.body[0]==1;
        download.transport=frame?(sendOrigin?&browser_origin_frames:&browser_frames):(assetRequest.kind==PublicScript||assetRequest.kind==PublicData||assetRequest.kind==MediaCorsData||assetRequest.kind==PublicStyle)?&browser_public_data:&browser_resources;
        download.embedded=frame;
        download.dataFormats=(assetRequest.kind==PublicData&&!icon)||assetRequest.kind==SameOriginData||mediaRequest(assetRequest.kind);
        auto& state=lanes[index];
        state.owner=this;
        download.assetRedirect=assetRequest.kind==Image&&!thumb?imageRedirect:mediaRequest(assetRequest.kind)?mediaRedirect:nullptr;
        if(mediaRequest(assetRequest.kind))native_copy(state.assetURL,sizeof(state.assetURL),assetRequest.url);
        download.assetRedirectContext=&state;
        state.assetPending=deferredAsset(assetRequest.kind);
        if(state.assetPending){
            native_copy(state.assetURL,sizeof(state.assetURL),assetRequest.url);
            state.assetKind=assetRequest.kind;
            memcpy(state.assetOrigin,assetRequest.body,sizeof(state.assetOrigin));
            state.assetSlice=native_monotonic_ms()+40;
        }
        state.bytes=asset;state.filled=0;state.binary=false;state.logged=false;
        state.assetSlice=native_monotonic_ms()+40;
        download.reader_formats=!mediaRequest(assetRequest.kind);download.subresource=true;
        download.page_write=download.dataFormats?dataWrite:nullptr;
        unsigned limit=style?sheets.available():resourceLimit(assetRequest.kind);
        if(icon)limit=iconBytes;
        if(thumb)limit=ScriptGrants::stillLimit(assetRequest.url);
        if(granted)limit=bundleBudget.available(false); // Wire bytes still fit the original lane.
        if(!download.begin_page(assetRequest.url,download.dataFormats?reinterpret_cast<char*>(&state):asset,
            download.dataFormats?native_https::DownloadLimit+1:limit+1,nullptr,0)){state.assetPending=false;postFailure=download.message;return false;}
        // A quiet frame can start a fetch from a timer or a click. Its
        // previous 7s/12s paint deadline may expire before the 12s idle
        // timeout can report the failure back to WebCore.
        extendFetchDeadline();
        return true;
    }
    void extendFetchDeadline(){
        auto next=native_monotonic_ms()+20000;
        if(next>deadline)deadline=next<hardDeadline?next:hardDeadline;
    }
    static int dataWrite(char* context,size_t,size_t offset,const unsigned char* bytes,size_t count){
        auto& state=*reinterpret_cast<Lane*>(context);
        if(state.download.response.media==native_https::Response::Binary){
            if(state.download.response.gzip||count>maxResource-state.filled)return 0;
            memcpy(state.bytes+state.filled,bytes,count);
            state.filled+=count;
        }else{
            if(offset>maxResource||count>maxResource-offset)return 0;
            memcpy(state.bytes+offset,bytes,count);
        }
        return 1;
    }
    bool fetch(){
        if(message.paired>3 || (message.paired&&(message.kind==PublicData||message.kind==SameOriginData||mediaRequest(message.kind)||message.kind==FrameDocument)))return false;
        if(message.paired==1){
            if(ahead||(!deferredAsset(message.kind)&&++requests>maxRequests))return false;
            hint=message;
            aheadLane=1;
            if(deferredAsset(message.kind)){
                for(unsigned i=0;i<2;++i)
                    if(lanes[i].assetPending&&sameAsset(lanes[i],message))aheadLane=i;
                if(lanes[aheadLane].assetPending&&!sameAsset(lanes[aheadLane],message)
                    &&!lanes[1-aheadLane].assetPending)aheadLane=1-aheadLane;
            }
            initialScriptPair=false;
            ahead=true;
            // GResolver permits only one active lookup. Resolve the
            // first asset before starting the hinted request.
            started=false;
            deferred=true;
            return true;
        }
        length=0;
        received={};
        stage=Size;
        if(message.paired>=2){
            if(!ahead||hint.kind!=message.kind)return false;
            for(unsigned i=0;i<sizeof(message.body);++i)if(message.body[i]!=hint.body[i])return false;
            ahead=false;
            if(message.paired==3){
                lanes[aheadLane].stop();
                stage=Request;
                return true;
            }
            for(unsigned i=0;i<sizeof(message.url);++i)
                if(message.url[i]!=hint.url[i])return false;
            lane=aheadLane;
            if(deferred)started=beginAsset(aheadLane,hint);
            deferred=false;
            if(started)stage=Fetch;
            else record(message.url,message.kind,0,0,false,postFailure?postFailure:"Request blocked or unavailable");
        }else{
            if(!deferredAsset(message.kind)&&++requests>maxRequests)return false;
            lane=ahead&&aheadLane==0?1:0;
            if(message.kind==PublicData||message.kind==SameOriginData||mediaRequest(message.kind)){
                lane=2;
                while(lane<2+maxDataStreams&&lanes[lane].streamActive)++lane;
                if(lane==2+maxDataStreams)return false;
            }
            if(deferredAsset(message.kind)){
                for(unsigned i=0;i<2;++i)
                    if(lanes[i].assetPending&&sameAsset(lanes[i],message))lane=i;
            }
            postFailure=nullptr;
            // A first script can synchronously create the body.
            // The worker then yields for first paint before consuming its hint.
            if(ahead){
                if(initialScriptPair)return false;
                initialScriptPair=policy.multiple&&!load.allowActive&&!refreshing&&
                    (message.kind==Script||message.kind==PublicScript);
            }
            if(beginAsset(lane,message))stage=Fetch;
            else record(message.url,message.kind,0,0,false,postFailure?postFailure:"Request blocked or unavailable");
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
    bool offerBytes(const void* data,unsigned count,unsigned id){
        auto address=native_platform_call(SYS_PRIVATE_VM,0,count,VM_READ|VM_WRITE);
        if((int64_t)address<=0)return false;
        memcpy((void*)address,data,count);
        IpcResource resource{uint64_t(address),count,id};
        if(!browser_ipc(pid,IPC_OFFER_RESOURCE,&resource,sizeof(resource)))return true;
        native_platform_call(SYS_PRIVATE_VM,address,count,VM_RELEASE);
        return false;
    }
    void offerChunk(){
        static_assert(IPC_RESOURCE_LIMIT==maxResource);
        received.descriptor=0;
        unsigned count=length-transferred;
        if(count>maxResource)count=maxResource;
        if(!++tag)++tag;
        if(offerBytes((documentReply?documentChunk:payload())+transferred,count,tag))received.descriptor=tag;
    }
    static void drainBuffered(native_https::Download& download){
        for(unsigned i=0;i<4&&download.active();++i){
            auto before=download.response.received;
            download.step();
            // The general downloader waits 30s without progress. End a
            // stalled subresource before the 20s frame budget instead,
            // so WebCore can dispatch its error and continue the page.
            if(download.active()&&download.now-download.progress>=12000)
                download.fail("Resource timed out");
            if(download.response.received<=before)break;
        }
    }
    void progress(){
        using namespace native_https;
        auto& download=lanes[lane].download;
        auto* asset=assetBuffer(lane);
        // Keep multi-policy script hints dormant until the actual request.
        // Their parser may yield to first paint between the two scripts.
        if(ahead&&deferred&&!initialScriptPair&&download.stage!=Download::Dns){
            deferred=false;
            started=beginAsset(aheadLane,hint);
        }
        if(ahead&&started&&aheadLane!=lane)drainBuffered(lanes[aheadLane].download);
        // Drain up to four buffered TLS reads. Stop immediately on a
        // would-block or a handshake step so input and paint remain responsive.
        auto initial=download.response.received;
        drainBuffered(download);
        if(!download.active()||download.response.received>initial)extendFetchDeadline();
        auto& state=lanes[lane];
        auto& response=download.response;
        if(download.dataFormats&&response.media==Response::Binary&&response.state!=Response::Headers){
            if(!state.logged){
                state.streamIndex=cursor;
                record(message.url,message.kind,response.status,response.received,download.reused);
                state.logged=true;
            }
            log[state.streamIndex].bytes=response.received;
            if(download.stage!=Download::Complete&&!download.active()){
                stage=Size;length=0;offer();received.binary=1;
                received.streamState=state.binary?3:0;received.streamID=lane;state.streamActive=false;
                record(message.url,message.kind,response.status,response.received,download.reused,download.message);
                return;
            }
            if((message.kind==PublicData||message.kind==MediaCorsData)&&(!response.publicRead||response.content_policy)){
                download.fail(!response.publicRead?"CORS":"Content security policy");
            }else if(!response.gzip){
                if(state.filled<65536&&download.active()&&native_monotonic_ms()<state.assetSlice)return;
                if(!state.binary){state.streamRequest=message;state.binary=true;}
                stage=Size;length=state.filled;
                offer();received.binary=1;
                received.streamState=download.active()?1:2;
                received.lengthKnown=response.known_length;
                received.contentLength=response.known_length?unsigned(response.content_length):0;
                received.avType=response.avType;received.crossOriginResource=response.crossOriginResource;
                received.streamID=lane;
                state.streamActive=received.streamState==1;
                if(!state.streamActive)record(message.url,message.kind,response.status,response.received,download.reused);
                state.filled=0;
                return;
            }
        }
        if(download.active()){
            if(deferredAsset(message.kind)&&state.assetPending&&download.stage!=Download::Dns
                &&native_monotonic_ms()>=state.assetSlice){
                length=0;received={};received.deferred=1;stage=Size;
            }
            return;
        }
        if(deferredAsset(message.kind))state.assetPending=false;
        if(message.kind==DataPost)memset(upload,0,post.size);
        stage=Size;
        auto& r=download.response;
        auto* entry=record(message.url,message.kind,r.status,r.received,download.reused);
        auto drop=[&](const char* reason){
            if(entry)native_copy(entry->reason,sizeof(entry->reason),reason);
        };
        if(message.kind==FrameDocument && r.frameRestriction)return drop(r.frameRestriction);
        if(message.kind==FrameDocument && (r.status==200||r.status==400) && r.state!=Response::Headers &&
           r.state!=Response::Failed && r.media!=Response::Html)return drop("Expected HTML");
        if(download.stage!=Download::Complete)return drop(download.message);
        const bool icon=message.kind==PublicData && policy.multiple && !load.allowActive;
        if(icon&&(!iconURL(message.url)||!policy.grants.booted||r.status!=200||
            r.media!=Response::Svg||r.received>iconBytes))return drop("Invalid icon");
        if(r.content_policy && message.kind==PublicData)
            return drop("Content security policy");
        if((message.kind==PublicStyle||message.kind==PublicScript||message.kind==PublicData)&&!r.publicRead)
            return drop("CORS");
        if((message.kind==FrameDocument&&((r.status!=200&&r.status!=400)||r.media!=Response::Html))||
           (!icon&&(message.kind==PublicData||message.kind==SameOriginData)&&r.media!=Response::Json&&r.media!=Response::Text)||
           ((message.kind==Style||message.kind==PublicStyle)&&r.media!=Response::Css)||
           (message.kind==Image&&!r.image()&&r.media!=Response::Svg)||
           ((message.kind==Script||message.kind==PublicScript)&&r.media!=Response::Javascript))return drop("Unexpected content type");
        length=r.received;
        if(!length)return drop("Empty response");
        // A paired request may have completed since beginAsset. Recheck
        // before inflating and never forward partial CSS on overflow.
        const bool app=message.kind==Style&&load.boundedScripts&&policy.grants.isStyle(message.url);
        unsigned limit=isSheet(message.kind)?sheets.available(app):resourceLimit(message.kind);
        if(icon)limit=iconBytes;
        if(message.kind==Image&&policy.multiple&&!policy.recoveredImages){
            limit=ScriptGrants::stillLimit(message.url);
            if(!policy.grants.thumbnail(message.url) || !ScriptGrants::stillResponse(r,limit,length)){
                length=0;return drop("Invalid thumbnail");
            }
            // The extra portrait margin never expands compressed input.
            if(r.gzip && limit>ScriptGrants::stillBytes)limit=ScriptGrants::stillBytes;
        }
        const bool bounded=policy.multiple&&message.kind==Script;
        bool eligible=bounded&&policy.grants.booted&&ScriptGrants::compatible(policy.grants.release,message.url);
#ifdef WYZAR_ASSET_TEST_PORT
        native_https::Url fixture;
        if(bounded&&fixture.parse(message.url)&&fixture.literal&&fixture.address==0x0a000202&&
           fixture.port==WYZAR_ASSET_TEST_PORT&&native_https::equalBytes(fixture.target,native_length(fixture.target),"/bundle.js"))eligible=true;
#endif
        if(bounded){
            limit=bundleBudget.available(eligible);
            if(length>limit){length=0;return drop("Document script limit");}
        }
        if(isSheet(message.kind)&&length>limit){
            length=0;
            return drop("Page CSS limit");
        }
        // One transient private destination, never the other download lane.
        // On failure no byte of the partially inflated program is offered.
        const bool separate=r.gzip&&eligible&&limit>maxScript;
        if(separate&&!expanded.ensure(limit+1,false)){length=0;return drop("Script buffer unavailable");}
        auto decoded=!r.gzip?BROWSER_GZIP_OK:separate?
            browser_gzip_into(asset,&length,limit+1,reinterpret_cast<uint8_t*>(expanded.data)):
            browser_gzip_decode(asset,&length,limit+1,compressed);
        if(separate)asset=expanded.data;
        if(decoded!=BROWSER_GZIP_OK){
            length=0;
            // Failure may have consumed the entire output buffer before
            // checksum validation. Bound repeated failed inflations too.
            if(isSheet(message.kind))sheets.accept(limit,app);
            if(bounded)bundleBudget.spent=maxScriptTotal;
            if(bounded&&decoded==BROWSER_GZIP_LIMIT)return drop("Document script limit");
            return drop("Gzip decode failed");
        }
        if(!length)return drop("Empty body");
        if(bounded&&!bundleBudget.accept(length,eligible)){
            length=0;return drop("Document script limit");
        }
        if(isSheet(message.kind)&&!sheets.accept(length,app)){
            length=0;
            return drop("Page CSS limit");
        }
        if(length&&message.kind==Image){
            unsigned char first=asset[0];
            if((r.media==Response::Png&&first!=137)||(r.media==Response::Jpeg&&first!=255)||
                (r.media==Response::WebP&&first!='R'))length=0;
        }
        unsigned policyBytes=0;
        bool frame=message.kind==FrameDocument;
        if(length && r.content_policy && (frame||message.kind==Script||message.kind==PublicScript)){
            // A script response may carry its own policy. Preserve the header
            // for WebCore without changing the embedding document's policy.
            PassivePolicy responsePolicy{};
            responsePolicy.capture(r);
            if(!responsePolicy.text[0] || r.policyLength>(separate?limit:resourceLimit(message.kind))-length){
                length=0;
                return drop("Unsupported response CSP");
            }
            if(frame){
                for(unsigned i=0;i+15<=r.policyLength;++i){
                    if(equal(responsePolicy.text+i,15,"frame-ancestors")){length=0;return drop("CSP frame-ancestors");}
                }
            }
            if(bounded){
                if(r.policyLength>maxScriptTotal-bundleBudget.spent){
                    length=0;return drop("Script policy limit");
                }
                bundleBudget.spent+=r.policyLength;
                bundleBudget.large|=length+r.policyLength>maxScript;
            }
            policyBytes=r.policyLength;
            memcpy(asset+length,responsePolicy.text,policyBytes);
            length+=policyBytes;
        }
        if(length&&state.stillHeld){
            // Only the active lane can settle a successful reservation.
            // A deferred retry has the same URL, origin and charge.
            if(message.kind!=Image || !policy.multiple || !sameAsset(state,message) ||
                state.stillHeld!=ScriptGrants::stillLimit(message.url) ||
                !policy.grants.finishStill(state.stillHeld,unsigned(r.received),length)){
                length=0;return drop("Thumbnail accounting");
            }
        }
        if(bounded)policy.grants.delivered(message.url);
        offer();
        received.binary=message.kind==DataPost&&r.media==Response::Binary;
        received.policyBytes=policyBytes;
        received.frameStatus=frame?r.status:0;
        received.requireCorp=frame && r.requireCorp;
        received.crossOriginResource=r.crossOriginResource;
        if(!length)drop("Invalid image");
    }
    int present(Surface& surface,Workers& client){
        NativeBuffer<uint32_t,width*height> next;
        unsigned long bytes=reply.rows*reply.columns*4;
        bool mapped=message.kind==SurfaceReady;
#ifdef WYZAR_ASSET_TEST_PORT
        // The local QEMU fixture must exercise ownership transfer.
        static_assert(width*height<=IPC_WEBCORE_MAX_PIXELS);
        if(!mapped||!message.paired)return -1;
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
        auto pointer=surface.pointer;
        unsigned pendingCount=surface.keyCount;
        auto postUntil=refreshing==&surface?surface.postUntil:0;
        auto typed=surface.typed;
        surface.clear(client);
        surface.postUntil=postUntil;
        if(refreshing==&surface){
            surface.typed=typed;
            surface.pointer=pointer;
            surface.keyCount=pendingCount;
            surface.clickX=pendingX;
            surface.clickY=pendingY;
        }
        surface.pixels=next;
        surface.mappedBytes=mapped?bytes:0;
        surface.info=reply;
        // Treat a renderer hint as untrusted, including on a policy page.
        // It can populate the address bar only on a user shortcut.
        if(reply.requested[0]){
            native_https::Url from,to;
            if(!from.parse(load.url)||!to.parse(reply.requested)||from.port!=to.port||
               !native_https::equal(to.host,native_length(to.host),from.host))
                surface.info.requested[0]=0;
        }
        surface.worker.peer=pid;
        surface.active=load.allowActive;
        surface.rateLimited=load.rateLimited;
        surface.initialSearch=load.search;
        surface.streaming=load.streaming;
        surface.policy=policy;
        surface.requests=requests;
        surface.sheets=sheets;surface.bundleBudget=bundleBudget;
        surface.quietFrames=0;
        // Service visible changes at interactive cadence. Unchanged frames
        // quickly back off, and input bypasses the timer entirely.
        observedFrame();
        surface.nextTick=native_monotonic_ms()+16;
        pid=0;
        return 1;
    }
    int pump(char* html,Surface& surface,Workers& client){
        // The UI may have been descheduled while the worker replied. Accept
        // a completed frame already in the queue at the soft deadline, but
        // never start new work after it or exceed the absolute cap.
        auto now=native_monotonic_ms();
        bool late=now>deadline;
        if(late&&(now>hardDeadline||!refreshing||stage!=Request))return -2;
        if(stage==Start&&!offset&&!load.documentChunks&&load.length>=8192){
            // Two in-flight slots per channel. Fall back to datagrams for
            // any remainder, including when a mapping cannot be allocated.
            for(unsigned i=0;i<2&&i*maxResource<load.length;++i){
                unsigned count=load.length-i*maxResource;
                if(count>maxResource)count=maxResource;
                if(!offerBytes(html+i*maxResource,count,i+1))break;
                ++load.documentChunks;
            }
        }
        for(unsigned budget=0;budget<16;++budget){
            if(stage==Fetch){
                progress();
#ifdef WYZAR_ASSET_TEST_PORT
                if(stage==Size&&length&&!received.descriptor)return -1;
#endif
                if(stage==Fetch)return 0;
            }

            if(stage==Request&&expanded.data)expanded.reset();
            if(stage==Size&&length>maxScript&&!received.descriptor)return -1;
            if(stage==Size)received.scrollHint=refreshing?scrollHint:0;
            void* parts[]={&load,html,&message,nullptr,&received,documentReply?documentChunk:payload(),&reply,compressed,&load.view,&ack,upload,audioInput,&audioResult};
            unsigned sizes[]={sizeof(load),load.length,sizeof(message),0,sizeof(received),length,sizeof(reply),reply.bytes,sizeof(load.view),sizeof(ack),post.size,audioPacket.bytes,sizeof(audioResult)};
            unsigned left=sizes[stage]-offset;
            int size=left>IPC_MAX?IPC_MAX:left;
            bool receive=stage==AudioBody||stage==Upload||stage==ChunkAck||stage==Request||stage==Metadata||stage==Pixels;
            int rc=browser_ipc(pid,receive?IPC_RECV:IPC_SEND,
                static_cast<uint8_t*>(parts[stage])+offset,size);
            if(rc==IPC_AGAIN)return late?-2:0;
            if(rc!=size)return -1;
            offset+=size;
            if(offset<sizes[stage])continue;
            offset=0;
            switch(stage){
            case Start:
                offset=load.documentChunks*maxResource;
                if(offset>=load.length){offset=0;stage=Request;}
                else stage=Html;
                break;
            case Repaint:
                // Charge the worker only after its viewport was delivered.
                if(load.rateLimited&&!refreshing->info.more){
                    auto end=native_monotonic_ms()+IPC_WEBCORE_TURN_MS;
                    deadline=end<hardDeadline?end:hardDeadline;
                }
                stage=Request;
                break;
            case Body: case Html: stage=Request;break;
            case AudioBody:
                audioResult=serviceAudio();stage=AudioReply;break;
            case AudioReply:
                stage=Request;break;
            case Upload:
                if(!fetch())return -1;
                if(stage!=Fetch)memset(upload,0,post.size);
                break;
            case Request:
                documentReply=false;
                if(message.kind==AudioPacket){
                    memcpy(&audioPacket,message.body,sizeof(audioPacket));
                    if(message.paired||message.url[0]||!audioPacket.source||++changes>256
                        ||(audioPacket.operation!=0&&audioPacket.operation!=1&&audioPacket.operation!=2&&audioPacket.operation!=4)
                        ||audioPacket.bytes>maxAudioPacket||(audioPacket.bytes&3)
                        ||(audioPacket.operation==1?!audioPacket.bytes:audioPacket.bytes))return -1;
                    if(audioPacket.bytes)stage=AudioBody;
                    else {audioResult=serviceAudio();stage=AudioReply;}
                    break;
                }
                if(message.kind==DocumentContinue){
                    if(!load.streaming||!readDocument||message.paired||message.url[0])return -1;
                    unsigned state=0;
                    length=readDocument(pid,documentChunk,sizeof(documentChunk),&state);
                    if(length>sizeof(documentChunk)||state<1||state>3)return -1;
                    documentReply=true;transferred=0;received={};received.length=length;received.streamState=state;
                    if(length)offerChunk();
                    stage=Size;
                    break;
                }
                if(message.kind==StreamContinue){
                    lane=message.paired>>1;
                    if(lane<2||lane>=2+maxDataStreams||!lanes[lane].streamActive||message.url[0])return -1;
                    bool abort=message.paired&1;
                    message=lanes[lane].streamRequest;
                    lanes[lane].streamActive=false;
                    if(abort){
                        auto& download=lanes[lane].download;
                        download.cancel();
                        record(message.url,message.kind,download.response.status,download.response.received,download.reused,"Cancelled by page");
                        length=0;offer();received.binary=1;received.streamState=3;received.streamID=lane;stage=Size;
                    }else {lanes[lane].assetSlice=native_monotonic_ms()+40;stage=Fetch;}
                    break;
                }
                if(late&&message.kind!=Unchanged&&!(message.kind==SurfaceReady&&message.paired))return -2;
                if(message.kind==PerformanceSample){
                    if(message.paired)return -1;
                    FrameSample next;
                    memcpy(&next,message.body,sizeof(next));
                    for(unsigned i=0;i<7;++i){
                        if(next.ms[i]>600000)return -1;
                        performance.ms[i]=next.ms[i];
                        if(next.ms[i]>performancePeak.ms[i])performancePeak.ms[i]=next.ms[i];
                    }
                    if(next.rasterPercent>100)return -1;
                    performance.rasterPercent=next.rasterPercent;performance.scrollCopies=next.scrollCopies;
                    performance.blurHits=next.blurHits;performance.blurMisses=next.blurMisses;
                    ++performanceSerial;
                    break;
                }
                if(message.kind==ConsoleBatch){
                    if(!message.paired||message.paired>2||++changes>256)return -1;
                    for(unsigned i=0;i<message.paired;++i){
                        ConsoleLine entry;
                        memcpy(&entry,message.body+i*sizeof(entry),sizeof(entry));
                        if(entry.level>2||entry.child>1||entry.host[sizeof(entry.host)-1]||entry.text[sizeof(entry.text)-1])return -1;
                        for(char c:entry.text)if(c&&(c<32||c>126))return -1;
                        for(char c:entry.host)if(c&&(c<32||c>126))return -1;
                        console[consoleCursor]=entry;
                        consoleCursor=(consoleCursor+1)%consoleSize;
                        if(consoleCount<consoleSize)++consoleCount;
                        ++consoleSerial;
                    }
                    break;
                }
                if(message.kind==WidgetEvent){
                    static const char* reasons[]={"","Frame press","Frame release","POST origin",
                        "POST policy","POST mode","POST body or size","Request limit","Loader cancelled","POST address",
                        "DOM click","Script or resource error","Promise rejected","Content policy","Message decode error"};
                    if(!load.rateLimited||!message.paired||message.paired>=sizeof(reasons)/sizeof(*reasons)||++changes>256)return -1;
                    record(load.url,message.paired>=PostOrigin&&message.paired<=PostAddress?DataPost:WidgetEvent,0,0,false,reasons[message.paired]);
                    break;
                }
                if(message.kind==DataPost){
                    if(message.paired||ahead||message.url[sizeof(message.url)-1])return -1;
                    memcpy(&post,message.body,sizeof(post));
                    if(!post.size||post.size>maxPost||post.type[sizeof(post.type)-1])return -1;
                    stage=Upload;
                    break;
                }
                if(message.kind==LocalStore||message.kind==SessionStore){
                    if(load.rateLimited||!load.allowActive||!local||++changes>256)return -1;
                    Store next{};
                    memcpy(&next,message.url,sizeof(next));
                    if(!next.valid())return -1;
                    auto& origins=message.kind==LocalStore?*local:surface.session;
                    if(auto* out=origins.find(load.url,next.count!=0))*out=next;
                    break;
                }
                // A script can update storage before the second asset is
                // consumed. Its acknowledgement still has to match the hint.
                // First mapped frame cancels only an unstarted, deferred
                // script hint. No data, download, or request credit is reused.
                // Real pairs still require the exact original acknowledgement.
                if(ahead&&initialScriptPair&&deferred&&!started&&message.kind==SurfaceReady&&message.paired){
                    ahead=deferred=initialScriptPair=false;
                    hint={};
                }
                if(ahead&&(message.kind!=hint.kind||message.paired==1))return -1;
                if(message.kind==QueryEnter&&refreshing){
                    native_https::Url origin;
                    bool enter=false;
                    for(auto k:load.view.keys){if(!k)break;if(k==13){enter=true;break;}}
                    if(!enter||message.paired||message.url[0]||message.body[sizeof(message.body)-1]||
                       !policy.multiple||policy.blockScripts||!policy.grants.booted||load.allowActive||
                       load.rateLimited||load.streaming||!origin.parse(load.url)||origin.port!=443||
                       !native_https::equalBytes(origin.host,native_length(origin.host),"www.youtube.com")||
                       !refreshing->typed.url(message.body,message.url,sizeof(message.url)))return -1;
                    refreshing->typed={};
                    return 3;
                }
                if((message.kind==FormGet||message.kind==FormPost||message.kind==AutoFormPost) && refreshing){
                    bool gesture=load.view.clickX;
                    for(auto k:load.view.keys)if(k==13)gesture=true;
                    native_https::Url from,to;
                    if((!gesture&&(message.kind!=AutoFormPost||load.rateLimited))||!load.allowActive||message.url[sizeof(message.url)-1]||
                       !from.parse(load.url)||!to.parse(message.url)||from.port!=to.port||
                       !native_https::equal(to.host,native_length(to.host),from.host))return -1;
                    if(message.kind==FormPost||message.kind==AutoFormPost){
                        if(message.body[sizeof(message.body)-1])return -1;
                        for(auto c:message.body)if(c&&(c<33||c>126))return -1;
                    }
                    return 3;
                }
                if(message.kind==Unchanged&&refreshing){
                    if(message.paired>2 || (message.paired==1&&!load.streaming) ||
                        (message.paired==2&&(!load.boundedScripts || load.streaming || load.rateLimited)))return -1;
                    const bool soon=message.paired==2&&policy.grants.scheduleSoon();
                    refreshing->worker.peer=pid;
                    refreshing->requests=requests;
                    refreshing->sheets=sheets;
                    refreshing->bundleBudget=bundleBudget;
                    refreshing->policy=policy;
                    // Poll quiet pages less often. Input, scroll and resize bypass
                    // this delay and queued resources continue on the next turn.
                    auto& quiet=refreshing->quietFrames;
                    if(soon)quiet=0;
                    else if(quiet<12)++quiet;
                    refreshing->nextTick=native_monotonic_ms()+(message.paired==1?(quiet==1?40:100):soon?32:refreshing->info.more?16:quiet==1?40:quiet==2?100:quiet<5?300:quiet<8?750:1500);
                    pid=0;
                    return 2;
                }
                if(message.kind==SurfaceReady&&message.paired){
                    IpcResource frame{0,sizeof(reply),message.paired};
                    if(browser_ipc(pid,IPC_TAKE_REPLY,&frame,sizeof(frame)))return -1;
                    memcpy(&reply,(void*)frame.address,sizeof(reply));
                    native_platform_call(SYS_PRIVATE_VM,frame.address,sizeof(reply),VM_RELEASE);
                    if(!reply.valid()||reply.columns!=load.view.columns||reply.rows!=load.view.rows)return -1;
                    return present(surface,client);
                }
                if(message.kind==Paint||message.kind==SurfaceReady)stage=Metadata;
                else if((!mediaRequest(message.kind)&&message.kind!=SameOriginData&&(message.kind<Style||message.kind>FrameDocument))||!fetch())return -1;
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
