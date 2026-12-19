#pragma once
#include "document.h"
namespace reader {
int construct(Document&,const char*,unsigned,bool);
enum ContentStatus { Failed, Static, Scripted, ScriptStopped, ScriptAvailable };
struct Request { unsigned length,scripting; };
struct Response {
    unsigned status,runs,bytes,links,limited;
    char title[128];
    bool valid(const Document& d) const{
        return status>=Static&&status<=ScriptAvailable&&runs<=4096&&bytes<sizeof(d.body)&&
               links<sizeof(d.links)&&limited<=1&&!title[127];
    }
};
inline bool validate(const Document& d){
    if(d.num>4096||d.used>=sizeof(d.body)||d.linkUsed>=sizeof(d.links)||
        d.body[d.used]||d.links[d.linkUsed]||d.links[0])return false;
    unsigned pos=0;
    for(unsigned i=0;i<d.num;++i){
        const auto& r=d.runs[i];
        if(r.start!=pos||!r.count||r.count>d.used-pos||r.link>d.linkUsed||
           (r.link&&(!d.links[r.link]||d.links[r.link-1]))||
           r.size<8||r.size>32||r.gap<0||r.gap>96||r.preserve>1||
           r.format.align>2||r.format.leading>96||r.format.width>2048||
           r.format.inset>48*256)return false;
        unsigned end=pos+r.count;
        while(pos<end){
            unsigned c=(unsigned char)d.body[pos++];
            if(c>=32&&c<127)continue;
            if(c<194||c>244)return false;
            unsigned extra=c<224?1:c<240?2:3;
            if(extra>end-pos)return false;
            unsigned first=(unsigned char)d.body[pos];
            if((c==224&&first<160)||(c==237&&first>=160)||
               (c==240&&first<144)||(c==244&&first>=144))return false;
            while(extra--)if((d.body[pos++]&192)!=128)return false;
        }
    }
    return pos==d.used;
}
}
