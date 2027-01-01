#include "media.h"
#include <sys/mman.h>
#include <png.h>
#include <zlib.h>
#include <string.h>
#include <stdlib.h>

// The browser supplies its idle frame transport buffer. No second 4 MiB
// allocation from the UI heap. Commit only after every gzip member passes
// zlib's checksum and length checks. Reserve a terminating byte for callers.
enum BrowserGzipResult browser_gzip_into(const char* bytes,unsigned* length,unsigned capacity,uint8_t* scratch){
    if(!bytes||!length||!scratch||!*length||capacity<2||*length>=capacity)return BROWSER_GZIP_INVALID;
    z_stream stream={0};
    int rc=inflateInit2(&stream,15+16);
    if(rc!=Z_OK)return rc==Z_MEM_ERROR?BROWSER_GZIP_MEMORY:BROWSER_GZIP_INVALID;
    stream.next_in=(Bytef*)bytes;
    stream.avail_in=*length;
    stream.next_out=scratch;
    stream.avail_out=capacity;
    enum BrowserGzipResult result=BROWSER_GZIP_INVALID;
    for(;;){
        rc=inflate(&stream,Z_FINISH);
        if(rc==Z_MEM_ERROR){result=BROWSER_GZIP_MEMORY;break;}
        if(!stream.avail_out){result=BROWSER_GZIP_LIMIT;break;}
        if(rc!=Z_STREAM_END)break;
        if(!stream.avail_in){
            *length=capacity-stream.avail_out;
            scratch[*length]=0;
            result=BROWSER_GZIP_OK;
            break;
        }
        if(inflateReset(&stream)!=Z_OK)break;
    }
    inflateEnd(&stream);
    return result;
}
enum BrowserGzipResult browser_gzip_decode(char* bytes,unsigned* length,unsigned capacity,uint8_t* scratch){
    enum BrowserGzipResult result=browser_gzip_into(bytes,length,capacity,scratch);
    if(result==BROWSER_GZIP_OK)memcpy(bytes,scratch,*length+1);
    return result;
}
int browser_gzip(char* bytes,unsigned* length,unsigned capacity){
    if(capacity<2||*length>=capacity)return 0;
    uint8_t* scratch=malloc(capacity);
    if(!scratch)return 0;
    int ok=browser_gzip_decode(bytes,length,capacity,scratch)==BROWSER_GZIP_OK;
    free(scratch);
    return ok;
}
void browser_drop_image(BrowserImage* image){
    if(image->pixels)munmap(image->pixels,(size_t)image->width*image->height*4);
    *image=(BrowserImage){0};
}
#include <src/webp/decode.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 4096
#include "third_party/stb/stb_image.h"

static uint32_t* allocate_image(unsigned w,unsigned h){
    if(!w||!h||w>4096||h>4096||w*h>4*1024*1024)return NULL;
    void* p=mmap(NULL,w*h*4,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    return p==MAP_FAILED?NULL:p;
}
static int finish_image(BrowserImage* out,uint32_t* pixels,unsigned w,unsigned h,int decoded){
    if(!pixels)return 0;
    if(!decoded||mprotect(pixels,w*h*4,PROT_READ)){
        munmap(pixels,w*h*4);
        return 0;
    }
    browser_drop_image(out);
    *out=(BrowserImage){pixels,w,h};
    return 1;
}
int browser_png(BrowserImage* out,const void* data,unsigned length){
    png_image image={.version=PNG_IMAGE_VERSION};
    if(!png_image_begin_read_from_memory(&image,data,length))return 0;
    image.format=PNG_FORMAT_BGRA;
    uint32_t* pixels=allocate_image(image.width,image.height);
    int ok=pixels&&png_image_finish_read(&image,NULL,pixels,0,NULL);
    png_image_free(&image);
    return finish_image(out,pixels,image.width,image.height,ok);
}
int browser_jpeg(BrowserImage* out,const void* data,unsigned length){
    int w,h,x,y,channels;
    const unsigned char* p=data;
    if(!p||length<4||length>0x7fffffff||p[0]!=255||p[1]!=216||
       p[length-2]!=255||p[length-1]!=217||!stbi_info_from_memory(p,length,&w,&h,&channels))return 0;
    uint32_t* pixels=allocate_image(w,h);
    if(!pixels)return 0;
    unsigned char* rgb=stbi_load_from_memory(p,length,&x,&y,&channels,3);
    int ok=rgb&&x==w&&y==h;
    if(ok)for(int i=0;i<w*h;++i)
        pixels[i]=0xff000000u|(rgb[i*3]<<16)|(rgb[i*3+1]<<8)|rgb[i*3+2];
    stbi_image_free(rgb);
    return finish_image(out,pixels,w,h,ok);
}
int browser_webp(BrowserImage* out,const void* data,unsigned length){
    WebPBitstreamFeatures info;
    if(WebPGetFeatures(data,length,&info)!=VP8_STATUS_OK||info.has_animation)return 0;
    unsigned w=info.width,h=info.height;
    uint32_t* pixels=allocate_image(w,h);
    int ok=pixels&&WebPDecodeBGRAInto(data,length,(uint8_t*)pixels,w*h*4,w*4);
    return finish_image(out,pixels,w,h,ok);
}
