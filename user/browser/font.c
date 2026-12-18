#include "engine.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>
#include <unicode/ubidi.h>
#include <unicode/ustring.h>
#include <hb-ot.h>
#include <glib.h>
#include <string.h>

extern const unsigned char _binary_selawk_ttf_start[],_binary_selawk_ttf_end[];
static FT_Library library;
static FT_Face face;
static hb_font_t* font;
static hb_buffer_t* buffer;
static int ppem;
static UBiDi* bidi;
static UChar units[256];
typedef struct {
    unsigned index,size;
    int left,top,width,rows;
    unsigned char coverage[48*48];
} Glyph;
static Glyph cache[384];

void browser_text_shutdown(void){
    if(bidi)ubidi_close(bidi);
    bidi=NULL;
    if(buffer)hb_buffer_destroy(buffer);
    if(font)hb_font_destroy(font);
    if(face)FT_Done_Face(face);
    if(library)FT_Done_FreeType(library);
    buffer=NULL;font=NULL;face=NULL;library=NULL;ppem=0;
}
int browser_text_init(void){
    if(face)return 1;
    UErrorCode status=U_ZERO_ERROR;
    bidi=ubidi_openSized(255,255,&status);
    if(U_FAILURE(status)||!bidi)goto fail;
    const unsigned char* data=_binary_selawk_ttf_start;
    unsigned length=(uintptr_t)_binary_selawk_ttf_end-(uintptr_t)data;
    if(FT_Init_FreeType(&library)||FT_New_Memory_Face(library,data,length,0,&face))goto fail;
    hb_blob_t* blob=hb_blob_create((const char*)data,length,HB_MEMORY_MODE_READONLY,NULL,NULL);
    hb_face_t* hf=hb_face_create(blob,0);
    font=hb_font_create(hf);
    hb_face_destroy(hf);
    hb_blob_destroy(blob);
    if(font==hb_font_get_empty())goto fail;
    hb_ot_font_set_funcs(font);
    buffer=hb_buffer_create();
    if(!hb_buffer_allocation_successful(buffer))goto fail;
    return 1;
fail:
    browser_text_shutdown();
    return 0;
}
static int rounded(int n){return (n+32)>>6;}
typedef struct {uint32_t* pixels;int w,h,x,y;uint32_t color;} Target;
static void draw(const Target* t,unsigned glyph,int px,int py);

// ICU reports logical offsets in UTF-16. Map both halves of a surrogate
// pair to the same input byte. HarfBuzz keeps byte clusters relative to
// the entire fragment, even when visual order differs from logical order.
static int compose(int size,const char* text,unsigned len,int* advances,const Target* target){
    if(!font||!text||!len||len>255||size<1||size>32)return -1;
    if(ppem!=size){
        if(FT_Set_Pixel_Sizes(face,0,size))return -1;
        hb_font_set_scale(font,size*64,size*64);
        ppem=size;
    }
    int32_t count=1,length=0;
    unsigned bytes[256];
    int ascii=1;
    for(unsigned j=0;j<len;++j){
        if(advances)advances[j]=-1;
        if((unsigned char)text[j]>=128)ascii=0;
    }
    if(!ascii){
        UErrorCode status=U_ZERO_ERROR;
        u_strFromUTF8(units,256,&length,text,len,&status);
        if(U_FAILURE(status))return -1;
        unsigned k=0;
        for(unsigned j=0;j<len;++j){
            unsigned c=(unsigned char)text[j];
            if((c&192)==128)continue;
            bytes[k++]=j;
            if(c>=240)bytes[k++]=j;
        }
        if(k!=(unsigned)length)return -1;
        bytes[k]=len;
        ubidi_setPara(bidi,units,length,UBIDI_DEFAULT_LTR,NULL,&status);
        count=ubidi_countRuns(bidi,&status);
        if(U_FAILURE(status)||count<=0)return -1;
    }
    int x=0;
    for(int32_t run=0;run<count;++run){
        unsigned start=0,end=len;
        UBiDiDirection direction=UBIDI_LTR;
        if(!ascii){
            int32_t first,n;
            direction=ubidi_getVisualRun(bidi,run,&first,&n);
            if(first<0||n<=0||first>length-n)return -1;
            start=bytes[first];end=bytes[first+n];
        }
        hb_buffer_clear_contents(buffer);
        hb_buffer_add_utf8(buffer,text,len,start,end-start);
        hb_buffer_set_language(buffer,hb_language_from_string("und",3));
        hb_buffer_set_direction(buffer,direction==UBIDI_RTL?HB_DIRECTION_RTL:HB_DIRECTION_LTR);
        hb_buffer_guess_segment_properties(buffer);
        hb_shape(font,buffer,NULL,0);
        if(!hb_buffer_allocation_successful(buffer))return -1;
        unsigned n;
        hb_glyph_info_t* info=hb_buffer_get_glyph_infos(buffer,&n);
        hb_glyph_position_t* pos=hb_buffer_get_glyph_positions(buffer,NULL);
        for(unsigned i=0;i<n;++i){
            int next=x+pos[i].x_advance;
            unsigned k=info[i].cluster;
            if(advances&&k<len){
                if(advances[k]<0)advances[k]=0;
                advances[k]+=rounded(next)-rounded(x);
            }
            if(target)draw(target,info[i].codepoint,target->x+rounded(x+pos[i].x_offset),
                           target->y+size-rounded(pos[i].y_offset));
            x=next;
        }
    }
    return rounded(x);
}
int browser_shape(int size,const char* text,unsigned len,int* advances){
    return compose(size,text,len,advances,NULL);
}
static Glyph* raster(unsigned index){
    Glyph* g=cache+(index*31u+ppem)%G_N_ELEMENTS(cache);
    if(g->index==index&&g->size==(unsigned)ppem)return g;
    if(FT_Load_Glyph(face,index,FT_LOAD_NO_HINTING|FT_LOAD_NO_BITMAP)||
       FT_Render_Glyph(face->glyph,FT_RENDER_MODE_NORMAL))return NULL;
    FT_Bitmap* b=&face->glyph->bitmap;
    if(b->pixel_mode!=FT_PIXEL_MODE_GRAY||b->width>48||b->rows>48)return NULL;
    g->index=index;g->size=ppem;
    g->left=face->glyph->bitmap_left;g->top=face->glyph->bitmap_top;
    g->width=b->width;g->rows=b->rows;
    for(unsigned y=0;b->width&&y<b->rows;++y)
        memcpy(g->coverage+y*48,b->buffer+(int)y*b->pitch,b->width);
    return g;
}
static uint32_t blend(uint32_t bg,uint32_t fg,unsigned a){
    unsigned b=255-a;
    uint32_t pixel=0xff000000;
    for(unsigned shift=0;shift<24;shift+=8)
        pixel|=((((fg>>shift)&255)*a+((bg>>shift)&255)*b+127)/255)<<shift;
    return pixel;
}
static void draw(const Target* t,unsigned glyph,int px,int py){
    Glyph* g=raster(glyph);
    if(!g)return;
    px+=g->left;py-=g->top;
    for(int j=0;j<g->rows;++j){
        if((unsigned)(py+j)>=(unsigned)t->h)continue;
        for(int k=0;k<g->width;++k){
            unsigned a=g->coverage[48*j+k];
            if(!a||(unsigned)(px+k)>=(unsigned)t->w)continue;
            uint32_t* p=t->pixels+(py+j)*t->w+(px+k);
            *p=blend(*p,t->color,a);
        }
    }
}
void browser_paint(uint32_t* pixels,int w,int h,int x,int y,int size,
                   const char* text,unsigned len,uint32_t color){
    Target target={pixels,w,h,x,y,color};
    compose(size,text,len,NULL,&target);
}
