#include <gio/gio.h>
#include "engine.h"

// There is one active verified page fetch across tabs. The caller owns the
// fixed buffer and keeps the final byte for the reader's terminator.
static GOutputStream* output;
void browser_page_close(void){
    if(!output)return;
    g_output_stream_close(output,NULL,NULL);
    g_clear_object(&output);
}
int browser_page_write(char* page,size_t capacity,size_t offset,const unsigned char* data,size_t n){
    if(!page||!data||offset>=capacity||n>=capacity-offset)return 0;
    if(!offset){
        browser_page_close();
        output=g_memory_output_stream_new(page,capacity-1,NULL,NULL);
    }
    if(!output)return 0;
    GMemoryOutputStream* mem=G_MEMORY_OUTPUT_STREAM(output);
    if(g_memory_output_stream_get_size(mem)!=capacity-1||
       g_memory_output_stream_get_data(mem)!=page||
       g_memory_output_stream_get_data_size(mem)!=offset)return 0;
    gsize written=0;
    return g_output_stream_write_all(output,data,n,&written,NULL,NULL)&&written==n;
}
