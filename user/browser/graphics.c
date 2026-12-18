#include "graphics.h"
#include <epoxy/gl.h>
#include <pixman.h>
#include <string.h>
int software_bind(uint32_t*,int,int);
void software_unbind(void);
int graphics_clear(uint32_t* pixels,int w,int h,uint32_t color){
    if(!software_bind(pixels,w,h))return 0;
    glViewport(0,0,w,h);
    glClearColor(((color>>16)&255)/255.f,((color>>8)&255)/255.f,(color&255)/255.f,(color>>24)/255.f);
    glClear(GL_COLOR_BUFFER_BIT);
    int ok=glGetError()==GL_NO_ERROR;
    software_unbind();
    return ok;
}
int graphics_clip_test(void){
    uint32_t pixels[64]={0};
    if(!software_bind(pixels,8,8))return 0;
    glEnable(GL_SCISSOR_TEST);
    glScissor(2,2,4,4);
    glClearColor(1,0,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    int ok=glGetError()==GL_NO_ERROR;
    software_unbind();
    for(int y=0;y<8;++y)for(int x=0;x<8;++x)
        if(pixels[8*y+x]!=(x>=2&&x<6&&y>=2&&y<6?0xffff0000u:0))return 0;
    return ok;
}
void graphics_copy(uint32_t* dest,const uint32_t* src,int w,int h){
    if(!pixman_blt((uint32_t*)src,dest,w,w,32,32,0,0,0,0,w,h))
        memcpy(dest,src,(size_t)w*h*4);
}

// Freestanding x86-64 helpers supplement the portable math routines.
float fabsf(float x){return __builtin_fabsf(x);}
float sqrtf(float x){__asm__("sqrtss %1,%0":"=x"(x):"x"(x));return x;}
double sqrt(double x){__asm__("sqrtsd %1,%0":"=x"(x):"x"(x));return x;}
double atan2(double y,double x){
    double angle;
    __asm__("fpatan":"=t"(angle):"0"(x),"u"(y):"st(1)");
    return angle;
}
