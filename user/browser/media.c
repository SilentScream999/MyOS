#include "media.h"
#include <sys/mman.h>
#include <png.h>
#include <zlib.h>
#include <string.h>
#include <stdlib.h>

int browser_gzip(char* bytes,unsigned* length,unsigned capacity){
    if(capacity<2||*length>=capacity)return 0;
    char* data=malloc(capacity);
    if(!data)return 0;
    z_stream stream={0};
    stream.next_in=(Bytef*)bytes;
    stream.avail_in=*length;
    stream.next_out=(Bytef*)data;
    stream.avail_out=capacity;
    int ok=0;
    if(inflateInit2(&stream,15+16)==Z_OK){
        if(inflate(&stream,Z_FINISH)==Z_STREAM_END&&!stream.avail_in&&stream.avail_out){
            *length=(unsigned)stream.total_out;
            memcpy(bytes,data,*length);
            bytes[*length]=0;
            ok=1;
        }
        inflateEnd(&stream);
    }
    free(data);
    return ok;
}
void browser_drop_image(BrowserImage* image){
    if(image->pixels)munmap(image->pixels,(size_t)image->width*image->height*4);
    *image=(BrowserImage){0};
}
int browser_png(BrowserImage* out,const void* data,unsigned length){
    png_image image={.version=PNG_IMAGE_VERSION};
    if(!png_image_begin_read_from_memory(&image,data,length))return 0;
    int ok=0;
    image.format=PNG_FORMAT_BGRA;
    if(image.width && image.height && image.width<=4096 && image.height<=4096 &&
       image.width*image.height<=1024*1024){
        size_t size=PNG_IMAGE_SIZE(image);
        void* pixels=mmap(NULL,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        if(pixels!=MAP_FAILED){
            if(png_image_finish_read(&image,NULL,pixels,0,NULL)&&!mprotect(pixels,size,PROT_READ)){
                browser_drop_image(out);
                *out=(BrowserImage){pixels,image.width,image.height};
                ok=1;
            }else munmap(pixels,size);
        }
    }
    png_image_free(&image);
    return ok;
}
