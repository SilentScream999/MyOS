#ifndef WYZAR_ARCHIVE_STREAM_H
#define WYZAR_ARCHIVE_STREAM_H
#include <stdint.h>
extern "C" void archive_stream_init(void*);
extern "C" int archive_stream_decode(void*,const uint8_t*,unsigned*,uint8_t*,uint8_t*,unsigned*,bool);
struct ArchiveInflater {
    alignas(16) uint8_t state[16384]{};
    uint8_t dictionary[32768]{};
    unsigned offset=0;
    void reset(){offset=0;archive_stream_init(state);}
    int process(const uint8_t* input,unsigned& bytes,bool more,const uint8_t*& output,unsigned& produced){
        output=dictionary+offset;produced=sizeof(dictionary)-offset;
        int status=archive_stream_decode(state,input,&bytes,dictionary,dictionary+offset,&produced,more);
        offset=(offset+produced)&32767;return status;
    }
};
#endif
