#pragma once
#include <stdint.h>
#include <stddef.h>
#include "tpm_handoff.h"

namespace tpm_replay {
struct Cursor {
    const uint8_t* data;
    unsigned end,pos=0;
    bool ok=true;
    const uint8_t* take(unsigned n){
        if(!ok||n>end-pos){ok=false;return nullptr;}
        pos+=n;
        return data+pos-n;
    }
    unsigned number(unsigned n=4){
        auto p=take(n);
        unsigned v=0;
        if(p)for(unsigned i=0;i<n;++i)v|=unsigned(p[i])<<(8*i);
        return v;
    }
};
inline bool equal(const uint8_t* a,const void* b,unsigned n){
    if(!a||!b)return false;
    for(unsigned i=0;i<n;++i)if(a[i]!=((const uint8_t*)b)[i])return false;
    return true;
}
// TCG EFI crypto-agile log starts with a legacy-format Spec ID event.
// Last is the offset of the final record, not the end of the buffer.
template<class Hash> tpm_handoff::Replay verify(Cursor c,unsigned last,bool legacy,
                                               unsigned alg,const uint8_t* expected,Hash hash){
    using namespace tpm_handoff;
    if(!last||last>=c.end||!expected||(alg!=4&&alg!=11)||(legacy&&alg!=4))return malformed;
    unsigned width=alg==4?20:32;
    unsigned ids[16]={4},sizes[16]={20},count=1;
    if(!legacy){
        if(c.number()!=0||c.number()!=3||!c.take(20))return malformed;
        unsigned size=c.number();
        Cursor spec{c.take(size),size};
        if(!c.ok||!equal(spec.take(16),"Spec ID Event03",16)||!spec.take(8))return malformed;
        count=spec.number();
        if(!count||count>16)return malformed;
        for(unsigned i=0;i<count;++i){
            ids[i]=spec.number(2);sizes[i]=spec.number(2);
            if(!sizes[i]||sizes[i]>64||(ids[i]==alg&&sizes[i]!=width))return malformed;
            for(unsigned j=0;j<i;++j)if(ids[j]==ids[i])return malformed;
        }
        if(!spec.take(spec.number(1))||spec.pos!=size)return malformed;
    }
    uint8_t values[3][32]{},pair[64];
    unsigned seen=0;
    bool locality=false;
    for(unsigned records=0;records<8192&&c.pos<=last;++records){
        bool final=c.pos==last;
        unsigned pcr=c.number(),type=c.number(),n=legacy?1:c.number();
        if(!n||n>count||pcr>=24)return malformed;
        const uint8_t* digest=nullptr;
        unsigned mask=0;
        for(unsigned i=0;i<n;++i){
            unsigned id=legacy?4:c.number(2),j=0;
            while(j<count&&ids[j]!=id)++j;
            if(j==count||(mask&(1u<<j)))return malformed;
            mask|=1u<<j;
            auto d=c.take(sizes[j]);
            if(!d)return malformed;
            if(id==alg)digest=d;
        }
        unsigned len=c.number();
        auto event=c.take(len);
        if(!event)return malformed;
        unsigned slot=pcr==0?0:pcr==4?1:pcr==7?2:3;
        if(type==3){
            if(pcr==0&&len==17&&equal(event,"StartupLocality",16)){
                if(locality||(seen&1)||(event[16]!=0&&event[16]!=3))return malformed;
                values[0][width-1]=event[16];locality=true;
            }
        }else if(slot<3){
            if(!digest)return malformed;
            for(unsigned j=0;j<width;++j){
                pair[j]=values[slot][j];pair[width+j]=digest[j];
            }
            if(!hash(pair,width*2,values[slot]))return malformed;
            seen|=1u<<slot;
        }
        if(final){
            if(seen!=7)return malformed;
            // TPM2_PCR_Read response already validated by Read::valid.
            for(unsigned i=0;i<3;++i)
                if(!equal(values[i],expected+i*(width+2),width))return mismatch;
            return matched;
        }
    }
    return malformed;
}
}
