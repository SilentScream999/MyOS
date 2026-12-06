#ifndef WYZAR_ZIP_DEFLATE_H
#define WYZAR_ZIP_DEFLATE_H
#include "native_ui.h"
// Bounded RFC 1951 encoder: fixed Huffman + a single-candidate LZ77 hash.
// Each independent <=32 KiB chunk ends at a byte boundary, so work can yield
// between chunks without retaining an unbounded stream or input dictionary.
struct ZipDeflater {
    static constexpr unsigned chunk=32768,capacity=chunk*9/8+32;
    int32_t recent[32768];
    uint8_t encoded[capacity];
    unsigned bytes=0,held=0;uint32_t pending=0;bool valid=true;
    void bits(unsigned value,unsigned count){
        pending|=(uint32_t)value<<held;held+=count;
        while(held>=8){if(bytes==capacity){valid=false;return;}encoded[bytes++]=(uint8_t)pending;pending>>=8;held-=8;}
    }
    void align(){if(held)bits(0,8-held);}
    void code(unsigned value,unsigned count){for(int i=(int)count-1;i>=0;--i)bits((value>>i)&1,1);}
    void symbol(unsigned value){
        if(value<144)code(value+0x30,8);
        else if(value<256)code(value-144+0x190,9);
        else if(value<280)code(value-256,7);
        else code(value-280+0xc0,8);
    }
    static unsigned hash(const uint8_t* p){return ((p[0]*251u+p[1])*251u+p[2])&32767;}
    unsigned encode(const uint8_t* input,unsigned size,bool final){
        if(size>chunk)return 0;bytes=held=pending=0;valid=true;
        for(auto& value:recent)value=-1;
        bits(final?1:0,1);bits(1,2);
        static constexpr unsigned lengths[]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
        static constexpr unsigned length_bits[]={0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
        static constexpr unsigned distances[]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
        static constexpr unsigned distance_bits[]={0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
        for(unsigned at=0;at<size;){unsigned match=0,distance=0;
            if(at+2<size){unsigned key=hash(input+at);int previous=recent[key];recent[key]=(int32_t)at;
                if(previous>=0&&at-(unsigned)previous<=32768){unsigned limit=size-at;if(limit>258)limit=258;
                    while(match<limit&&input[previous+match]==input[at+match])++match;
                    distance=at-(unsigned)previous;}}
            if(match>=3){unsigned l=0,d=0;while(l<28&&lengths[l+1]<=match)++l;while(d<29&&distances[d+1]<=distance)++d;
                symbol(257+l);bits(match-lengths[l],length_bits[l]);code(d,5);bits(distance-distances[d],distance_bits[d]);
                for(unsigned i=1;i<match&&at+i+2<size;++i)recent[hash(input+at+i)]=(int32_t)(at+i);
                at+=match;
            }else symbol(input[at++]);
        }
        symbol(256);
        if(!final){bits(0,3);align();bits(0,16);bits(65535,16);}else align();
        if(!valid)return 0;
        // Incompressible data uses a stored DEFLATE block instead of expanding
        // to nine-bit literals. This also limits per-chunk overhead to 5 bytes.
        if(bytes>size+5){encoded[0]=final?1:0;encoded[1]=(uint8_t)size;encoded[2]=(uint8_t)(size>>8);
            encoded[3]=(uint8_t)~size;encoded[4]=(uint8_t)(~size>>8);memcpy(encoded+5,input,size);bytes=size+5;}
        return bytes;
    }
};
#endif
