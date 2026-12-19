#pragma once
#include <stdint.h>

// One navigation per restricted process, x86-64 little endian. No pointers,
// ambient session state or script execution across the datagram boundary.
namespace WebFrame {
constexpr unsigned magic=0x31504657, width=900, height=1024, maxLinks=64;
constexpr unsigned maxBytes=width*height*4+16384;
struct Load {
    uint32_t version, length;
    char url[2049];
    uint8_t reserved[3];
};
struct Link {
    uint16_t left,top,right,bottom;
    char href[512];
};
struct Reply {
    uint32_t version, bytes, count, rows;
    char title[128];
    Link links[maxLinks];
    bool valid() const {
        if(version!=magic||!bytes||bytes>maxBytes||count>maxLinks||!rows||rows>height)return false;
        for(unsigned i=0;i<count;++i){
            const auto& a=links[i];
            if(!a.href[0]||a.left>=a.right||a.top>=a.bottom||a.right>width||a.bottom>rows||a.href[511])return false;
            for(unsigned j=0;a.href[j];++j)if((unsigned char)a.href[j]<=32||(unsigned char)a.href[j]>=127)return false;
        }
        for(unsigned char c:title)if(c && (c<32||c>=127))return false;
        return !title[127];
    }
};
static_assert(sizeof(Load)==2060 && sizeof(Reply)==33424);
}
