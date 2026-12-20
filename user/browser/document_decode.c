#include "media.h"
#include <zlib.h>
#include <stdlib.h>
#include <string.h>

// Incremental main-document decoding. Bytes may be rendered before EOF,
// but EOF and every gzip member's checksum must still validate.
int browser_document_init(BrowserDocument* doc,char* output,unsigned capacity,int gzip){
    if(!doc||!output||capacity<2)return 0;
    memset(doc,0,sizeof(*doc));doc->bytes=output;doc->capacity=capacity;doc->gzip=!!gzip;
    if(gzip){
        z_stream* stream=calloc(1,sizeof(*stream));
        if(!stream){memset(doc,0,sizeof(*doc));return 0;}
        if(inflateInit2(stream,31)!=Z_OK){free(stream);memset(doc,0,sizeof(*doc));return 0;}
        doc->inflater=stream;
    }
    output[0]=0;return 1;
}
void browser_document_close(BrowserDocument* doc){
    if(!doc)return;
    if(doc->inflater){inflateEnd(doc->inflater);free(doc->inflater);}
    memset(doc,0,sizeof(*doc));
}
int browser_document_write(BrowserDocument* doc,const void* input,unsigned count,int final){
    if(!doc||!doc->bytes||(!input&&count)||doc->error||doc->finished)return -1;
    if(!doc->gzip){
        if(count>=doc->capacity-doc->size)return doc->error=-2;
        if(count)memcpy(doc->bytes+doc->size,input,count);
        doc->size+=count;
    }else{
        z_stream* stream=doc->inflater;
        stream->next_in=(Bytef*)input;stream->avail_in=count;
        int again=count!=0;
        while(again){
            if(doc->ended){
                if(inflateReset2(stream,31)!=Z_OK)return doc->error=-1;
                doc->ended=0;
            }
            unsigned room=doc->capacity-1-doc->size;
            unsigned char overflow;
            stream->next_out=room?(Bytef*)doc->bytes+doc->size:&overflow;
            stream->avail_out=room?room:1;
            unsigned before=stream->avail_in,available=stream->avail_out;
            int rc=inflate(stream,Z_NO_FLUSH);
            unsigned produced=available-stream->avail_out;
            if(!room&&produced)return doc->error=-2;
            doc->size+=produced;
            if(rc==Z_STREAM_END){doc->ended=1;++doc->members;}
            else if(rc!=Z_OK&&rc!=Z_BUF_ERROR)return doc->error=rc==Z_MEM_ERROR?-3:-1;
            if(before==stream->avail_in&&!produced){
                if(stream->avail_in)return doc->error=-1;
                break;
            }
            again=stream->avail_in || (rc==Z_OK&&!stream->avail_out);
        }
        if(final&&(!doc->members||!doc->ended))return doc->error=-1;
    }
    doc->bytes[doc->size]=0;
    doc->finished=!!final;
    return final?1:0;
}
