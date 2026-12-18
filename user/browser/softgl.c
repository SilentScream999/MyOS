// PortableGL has private enum values. Translate the limited set of
// standard GL tokens exported by this static dispatch profile.
#include <stdbool.h>
#define PGL_ARGB32
#define PGL_MAX_VERTICES 256
#define GL_MAX_VERTEX_ATTRIBS 4
#define PGL_CHUNK_PRIMS 64
#define PGL_NO_DEPTH_NO_STENCIL
#define PGL_EXCLUDE_STUBS
#define PORTABLEGL_IMPLEMENTATION
#include "third_party/portablegl/portablegl.h"
static glContext surface;
static int current;
int software_bind(uint32_t* pixels,int w,int h){
    if(current||!pixels||w<=0||h<=0)return 0;
    current=init_glContext(&surface,&pixels,w,h);
    return current;
}
void software_unbind(void){
    if(current)free_glContext(&surface);
    current=0;
}
bool epoxy_is_desktop_gl(void){return current!=0;}
static void clear_mask(unsigned mask){glClear(mask==0x4000?GL_COLOR_BUFFER_BIT:~0u);}
static void enable(unsigned cap){glEnable(cap==0x0c11?GL_SCISSOR_TEST:~0u);}
static void disable(unsigned cap){glDisable(cap==0x0c11?GL_SCISSOR_TEST:~0u);}
static unsigned error(void){
    switch(glGetError()){
    case GL_NO_ERROR:return 0;
    case GL_INVALID_ENUM:return 0x500;
    case GL_INVALID_VALUE:return 0x501;
    case GL_OUT_OF_MEMORY:return 0x505;
    default:return 0x502;
    }
}
void* epoxy_get_core_proc_address(const char* name,int version){
    if(!current||version!=10)return NULL;
    if(!strcmp(name,"glClear"))return clear_mask;
    if(!strcmp(name,"glClearColor"))return glClearColor;
    if(!strcmp(name,"glGetError"))return error;
    if(!strcmp(name,"glEnable"))return enable;
    if(!strcmp(name,"glDisable"))return disable;
    if(!strcmp(name,"glScissor"))return glScissor;
    if(!strcmp(name,"glViewport"))return glViewport;
    return NULL;
}
