#ifndef WYZAR_PNG_STREAM_H
#define WYZAR_PNG_STREAM_H
#include "zip_deflate.h"
// RGB PNG with Sub filtering and bounded fixed-Huffman Deflate. No whole-file
// output buffer, compression search across chunks, or compositor involvement.
struct PngStream {
    using Write=bool (*)(void*,const uint8_t*,unsigned);
    Write write;void* context;const uint32_t* pixels;
    unsigned stride,x,y,width,height;uint64_t done=0,total=0;
    uint32_t adler_a=1,adler_b=0;bool first=true,finished=false;
    ZipDeflater deflater;uint8_t raw[8192],packet[ZipDeflater::capacity+6];
    static void be32(uint8_t* p,uint32_t v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
    static uint32_t crc(uint32_t c,const uint8_t* p,unsigned n){
        static uint32_t table[256];static bool ready=false;
        if(!ready){for(unsigned i=0;i<256;++i){uint32_t v=i;for(int j=0;j<8;++j)v=(v>>1)^(0xedb88320u&(0u-(v&1)));table[i]=v;}ready=true;}
        while(n--)c=table[(c^*p++)&255]^(c>>8);return c;
    }
    bool chunk(const char* type,const uint8_t* p,unsigned n){
        uint8_t header[8],tail[4];be32(header,n);memcpy(header+4,type,4);
        uint32_t c=crc(crc(0xffffffff,header+4,4),p,n);be32(tail,~c);
        return write(context,header,8)&&(!n||write(context,p,n))&&write(context,tail,4);
    }
    bool begin(const uint32_t* source,unsigned source_w,unsigned source_h,unsigned left,unsigned top,unsigned w,unsigned h,Write sink,void* opaque){
        if(!source||!sink||!w||!h||left>=source_w||top>=source_h||w>source_w-left||h>source_h-top||
            (uint64_t)w*h>8ull*1024*1024)return false;
        pixels=source;stride=source_w;x=left;y=top;width=w;height=h;write=sink;context=opaque;
        done=0;total=((uint64_t)w*3+1)*h;adler_a=1;adler_b=0;first=true;finished=false;
        const uint8_t signature[]={137,80,78,71,13,10,26,10};uint8_t header[13]{};
        be32(header,w);be32(header+4,h);header[8]=8;header[9]=2;
        return write(context,signature,8)&&chunk("IHDR",header,13);
    }
    // -1 failure, 0 complete, 1 more work. At most 8 KiB of pixels per step.
    int step(){
        if(finished)return 0;
        unsigned n=total-done>sizeof(raw)?sizeof(raw):(unsigned)(total-done);
        uint64_t row_bytes=(uint64_t)width*3+1;
        for(unsigned i=0;i<n;++i){uint64_t at=done+i;unsigned ry=at/row_bytes,col=at%row_bytes;uint8_t v=1;
            if(col){unsigned cx=(col-1)/3,shift=16-((col-1)%3)*8;
                uint32_t p=pixels[(uint64_t)(y+ry)*stride+x+cx],previous=cx?pixels[(uint64_t)(y+ry)*stride+x+cx-1]:0;
                v=(uint8_t)((p>>shift)-(previous>>shift));}
            raw[i]=v;adler_a=(adler_a+v)%65521;adler_b=(adler_b+adler_a)%65521;
        }
        done+=n;bool final=done==total;unsigned at=0;
        if(first){packet[at++]=0x78;packet[at++]=0x01;first=false;}
        unsigned encoded=deflater.encode(raw,n,final);if(!encoded)return -1;
        memcpy(packet+at,deflater.encoded,encoded);at+=encoded;
        if(final){be32(packet+at,adler_b<<16|adler_a);at+=4;}
        if(!chunk("IDAT",packet,at))return -1;
        if(final){if(!chunk("IEND",nullptr,0))return -1;finished=true;return 0;}
        return 1;
    }
};
#endif
