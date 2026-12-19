#pragma once
#include <stdint.h>

// One navigation per restricted process, x86-64 little endian. No pointers,
// ambient session state or executable addresses across the datagram boundary.
namespace WebFrame {
constexpr unsigned magic=0x42504658, width=1440, height=1024, maxLinks=64;
constexpr unsigned maxBytes=width*height*4+16384;
constexpr unsigned maxDocument=4*1024*1024;
constexpr unsigned maxResource=512*1024, maxScript=4*1024*1024, maxResources=160;
enum Kind : uint32_t { Paint=1, Style, Image, Script, PublicData, PublicStyle, PublicScript, Unchanged, SurfaceReady, FormGet, FormPost, LocalStore, SessionStore };
struct AssetReply {
    uint32_t length;
    uint32_t plainText;
    uint32_t svg;
    uint32_t descriptor;
};
struct Message {
    uint32_t kind;
    char url[1536];
    char body[496]{};
    uint32_t paired{};
};
struct Viewport {
    uint32_t columns, rows, scroll;
    uint16_t clickX, clickY; // One-based. Zero means no input.
    uint8_t keys[64];
    bool valid() const { return columns && columns<=width && rows && rows<=height && scroll<=0x3fffffff; }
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
    uint8_t reserved[3];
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
    bool valid() const {
        if(progress>100||textFocus>1||more>1||version!=magic||!bytes||bytes>maxBytes||count>maxLinks||!rows||rows>height)return false;
        if(!columns||columns>width||total<rows||total>0x3fffffff||scroll>total-rows)return false;
        for(unsigned i=0;i<count;++i){
            const auto& a=links[i];
            if(!a.href[0]||a.left>=a.right||a.top>=a.bottom||a.right>columns||a.bottom>rows||a.href[511])return false;
            for(unsigned j=0;a.href[j];++j)if((unsigned char)a.href[j]<=32||(unsigned char)a.href[j]>=127)return false;
        }
        for(unsigned char c:title)if(c && (c<32||c>=127))return false;
        return !title[127];
    }
};
static_assert(sizeof(Load)==13368 && sizeof(Reply)==33448);
}
