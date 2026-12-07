/* Bounded read-only WAD cache. GPL-2.0-or-later. */
#include "libc/doom_libc.h"
#include "w_file.h"

#define WAD_BLOCK 65536u
#define WAD_LINES 4
typedef struct {unsigned base,count;uint64_t age;unsigned char bytes[WAD_BLOCK];} WadLine;
typedef struct {wad_file_t wad;FILE*f;uint64_t clock;WadLine lines[WAD_LINES];} CachedWad;
unsigned doom_wad_reads,doom_wad_hits,doom_wad_bytes;
extern wad_file_class_t stdc_wad_file;
static wad_file_t*open_wad(char*path){
    FILE*f=fopen(path,"rb");if(!f)return NULL;
    long length=doom_call(8,f->fd,0,SEEK_END,0,0);
    if(length<0||length>128*1024*1024){fclose(f);return NULL;}
    CachedWad*w=calloc(1,sizeof(*w));if(!w){fclose(f);return NULL;}
    w->wad.file_class=&stdc_wad_file;w->wad.length=length;w->f=f;return &w->wad;
}
static void close_wad(wad_file_t*file){CachedWad*w=(CachedWad*)file;fclose(w->f);free(w);}
static size_t read_wad(wad_file_t*file,unsigned offset,void*out,size_t n){
    CachedWad*w=(CachedWad*)file;size_t done=0;if(offset>=file->length)return 0;
    if(n>file->length-offset)n=file->length-offset;
    while(done<n){
        unsigned base=offset&~(WAD_BLOCK-1);WadLine*line=NULL;
        for(unsigned i=0;i<WAD_LINES;++i)if(w->lines[i].count&&w->lines[i].base==base){line=w->lines+i;++doom_wad_hits;break;}
        if(!line){
            line=w->lines;for(unsigned i=1;i<WAD_LINES;++i)if(w->lines[i].age<line->age)line=w->lines+i;
            line->count=0;line->base=base;
            if(doom_call(8,w->f->fd,base,SEEK_SET,0,0)<0)break;
            unsigned want=file->length-base;if(want>WAD_BLOCK)want=WAD_BLOCK;
            while(line->count<want){
                doom_io_service();long got=doom_call(0,w->f->fd,(unsigned long)(line->bytes+line->count),want-line->count,0,0);doom_io_service();
                ++doom_wad_reads;if(got<=0||(unsigned long)got>want-line->count)break;
                line->count+=got;doom_wad_bytes+=got;
            }
            // Do not retain a short/error fill as a complete cached block.
            if(line->count!=want){line->count=0;break;}
        }
        line->age=++w->clock;unsigned at=offset-base;
        unsigned take=line->count-at;if(take>n-done)take=n-done;
        memcpy((char*)out+done,line->bytes+at,take);offset+=take;done+=take;
    }return done;
}
wad_file_class_t stdc_wad_file={open_wad,close_wad,read_wad};
