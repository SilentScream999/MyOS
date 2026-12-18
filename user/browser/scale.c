#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "media.h"
#include <cairo.h>
#include <sys/mman.h>

// Input pages are read-only straight BGRA. Cairo ARGB32 is premultiplied.
// Keep opaque images zero-copy and transform alpha in a temporary mapping.
int browser_scale(uint32_t* dst,int stride,int w,int h,const BrowserImage* image){
    uint32_t* pixels=image->pixels;
    size_t count=(size_t)image->width*image->height;
    for(size_t i=0;i<count;i++){
        if((pixels[i]>>24)==255)continue;
        pixels=mmap(NULL,count*4,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE,-1,0);
        if(pixels==MAP_FAILED)return 0;
        for(size_t j=0;j<count;j++){
            unsigned p=image->pixels[j],a=p>>24;
            pixels[j]=(a<<24)|((((p>>16&255)*a+127)/255)<<16)|
                ((((p>>8&255)*a+127)/255)<<8)|(((p&255)*a+127)/255);
        }
        break;
    }
    cairo_surface_t* src=cairo_image_surface_create_for_data((unsigned char*)pixels,
        CAIRO_FORMAT_ARGB32,image->width,image->height,image->width*4);
    cairo_surface_t* target=cairo_image_surface_create_for_data((unsigned char*)dst,
        CAIRO_FORMAT_ARGB32,w,h,stride*4);
    cairo_t* cr=cairo_create(target);
    cairo_scale(cr,(double)w/image->width,(double)h/image->height);
    cairo_set_source_surface(cr,src,0,0);
    cairo_pattern_set_extend(cairo_get_source(cr),CAIRO_EXTEND_PAD);
    cairo_pattern_set_filter(cairo_get_source(cr),CAIRO_FILTER_BILINEAR);
    cairo_paint(cr);
    cairo_surface_flush(target);
    int ok=cairo_status(cr)==CAIRO_STATUS_SUCCESS&&cairo_surface_status(target)==CAIRO_STATUS_SUCCESS;
    cairo_destroy(cr);
    cairo_surface_destroy(target);
    cairo_surface_destroy(src);
    if(pixels!=image->pixels)munmap(pixels,count*4);
    return ok;
}

// Cairo uses rand only to choose cache eviction victims.
int rand(void){
    static uint32_t seed=1;
    seed=seed*1664525u+1013904223u;
    return seed>>1;
}
char* strdup(const char* s){
    size_t n=strlen(s)+1;
    char* p=malloc(n);
    return p?memcpy(p,s,n):NULL;
}
