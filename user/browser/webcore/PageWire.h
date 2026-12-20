#pragma once
#include <stdint.h>

// One navigation per restricted process, x86-64 little endian. No pointers,
// ambient session state or executable addresses across the datagram boundary.
namespace WebFrame {
constexpr unsigned magic=0x42504676, width=1440, height=1024, maxLinks=64;
constexpr unsigned maxBytes=width*height*4+16384;
constexpr unsigned maxDocument=4*1024*1024, documentSlice=256*1024;
constexpr unsigned maxResource=512*1024, maxScript=4*1024*1024, maxResources=160, maxRequests=4096;
enum Kind : uint32_t { Paint=1, Style, Image, Script, PublicData, PublicStyle, PublicScript, FrameDocument, DataPost, Unchanged, SurfaceReady, FormGet, FormPost, LocalStore, SessionStore, WidgetEvent, ConsoleBatch, SameOriginData, AutoFormPost, StreamContinue, PerformanceSample, DocumentContinue, MediaData, MediaCorsData, AudioPacket };
constexpr bool mediaRequest(unsigned kind){return kind==MediaData||kind==MediaCorsData;}
struct AudioPacketInfo { uint32_t source,operation,bytes; };
constexpr unsigned maxAudioPacket=32768;
struct FrameSample { uint32_t ms[7]; uint32_t rasterPercent{},scrollCopies{},blurHits{},blurMisses{}; };
struct ConsoleLine {
    uint32_t level, line, column, child;
    char host[56], text[176];
};
enum WidgetCode : uint32_t { FramePress=1, FrameRelease, PostOrigin, PostPolicy, PostMode,
    PostBody, PostLimit, PostLoader, PostAddress, DomClick, FrameError,
    FrameRejection, FramePolicy, FrameMessageError };
// The IPC offer remains 512 KiB. A larger resource travels in checked
// chunks through the same preallocated script buffer.
constexpr unsigned resourceLimit(unsigned kind) {
    return kind==Script||kind==PublicScript ? maxScript :
        kind==Style||kind==PublicStyle ? 1024*1024 : kind==Image ? 2*1024*1024 : maxResource;
}
constexpr unsigned maxPost=64*1024, maxDataStreams=4;
struct PostInfo {
    uint32_t size;
    char type[96];
};
struct AssetReply {
    uint32_t length;
    uint32_t plainText;
    uint32_t svg;
    uint32_t descriptor;
    uint32_t requireCorp{},crossOriginResource{};
    uint32_t policyBytes{}; // Trailing CSP bytes on embedded HTML and scripts.
    uint32_t binary{};
    uint32_t frameStatus{};
    uint32_t streamState{}; // 1 continues, 2 completed, 3 failed or cancelled.
    uint32_t scrollHint{}; // One-based pending scroll, zero for no input.
    uint32_t deferred{}; // Asset remains in the broker for a later foreground turn.
    uint32_t avType{}; // 0 octet stream, 1 MP4 video, 2 MP4 audio, 3 MP3, 4 PCM WAV.
    uint32_t streamID{}; // Dedicated broker lane, scoped to this renderer.
    uint32_t contentLength{},lengthKnown{}; // Validated, uncompressed binary response length.
};
struct Message {
    uint32_t kind;
    char url[1536];
    char body[496]{};
    uint32_t paired{}; // Resource pair state, or a mapped Reply tag on SurfaceReady.
};
static_assert(sizeof(PostInfo)<=sizeof(Message::body));
struct Viewport {
    uint32_t columns, rows, scroll;
    uint16_t clickX, clickY; // One-based. Zero means no input.
    uint8_t keys[64];
    int16_t releaseX{},releaseY{}; // Zero-based, may be outside the view.
    uint32_t released{};
    uint32_t profile{};
    bool valid() const { return profile<=2 && columns && columns<=width && rows && rows<=height && scroll<=0x3fffffff; }
};
// Bounded UTF-16 records keep embedded NULs and lone surrogates intact.
struct Store {
    struct Item { uint16_t keys,values; char16_t key[32],value[92]; };
    uint32_t count;
    Item items[6];
    bool valid() const {
        if(count>6)return false;
        for(unsigned i=0;i<count;++i)
            if(items[i].keys>32||items[i].values>92)return false;
        return true;
    }
};
static_assert(sizeof(Store)==1516);
static_assert(sizeof(Store)<=sizeof(Message::url));
struct Load {
    Viewport view;
    uint32_t allowActive;
    uint32_t version, length;
    char url[2049];
    uint8_t documentChunks, search, rateLimited, streaming, disableBlurMemo;
    Store local,session;
    char contentPolicy[8192];
};
struct Link {
    uint16_t left,top,right,bottom;
    char href[512];
};
struct Reply {
    uint32_t version, bytes, count, rows;
    uint32_t columns, scroll, total, textFocus, more, progress;
    char title[128];
    Link links[maxLinks];
    char requested[2049];
    char searchCookie[1536];
    bool valid() const {
        if(progress>100||textFocus>1||more>1||version!=magic||!bytes||bytes>maxBytes||count>maxLinks||!rows||rows>height)return false;
        if(!columns||columns>width||total<rows||total>0x3fffffff||scroll>total-rows)return false;
        for(unsigned i=0;i<count;++i){
            const auto& a=links[i];
            if(!a.href[0]||a.left>=a.right||a.top>=a.bottom||a.right>columns||a.bottom>rows||a.href[511])return false;
            for(unsigned j=0;a.href[j];++j)if((unsigned char)a.href[j]<=32||(unsigned char)a.href[j]>=127)return false;
        }
        for(unsigned char c:title)if(c && (c<32||c>=127))return false;
        return !title[127] && !requested[2048] && !searchCookie[1535];
    }
};
static_assert(sizeof(Load)==13384 && sizeof(Reply)==37036);
}
