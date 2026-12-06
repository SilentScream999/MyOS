// Pinned miniz low-level coroutine; no allocation or archive parsing here.
#include "third_party/miniz/wyzar_tinfl.h"
#include "third_party/miniz/miniz_tinfl.c"
#include "archive_stream.h"
static_assert(sizeof(tinfl_decompressor)<=16384);
extern "C" void archive_stream_init(void* state){tinfl_init((tinfl_decompressor*)state);}
extern "C" int archive_stream_decode(void* state,const uint8_t* input,unsigned* input_bytes,uint8_t* start,uint8_t* next,unsigned* output_bytes,bool more){
    size_t in=*input_bytes,out=*output_bytes;
    int result=tinfl_decompress((tinfl_decompressor*)state,input,&in,start,next,&out,more?TINFL_FLAG_HAS_MORE_INPUT:0);
    *input_bytes=(unsigned)in;*output_bytes=(unsigned)out;return result;
}
// Compatibility helper for bounded test/probe buffers; production extraction
// uses the streaming API above, retaining only a dictionary and small chunks.
extern "C" int archive_inflate(char* output,unsigned capacity,const char* input,unsigned bytes){
    tinfl_decompressor state;tinfl_init(&state);size_t in=bytes,out=capacity;
    int result=tinfl_decompress(&state,(const mz_uint8*)input,&in,(mz_uint8*)output,(mz_uint8*)output,&out,TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    return result==TINFL_STATUS_DONE&&in==bytes?(int)out:-1;
}
