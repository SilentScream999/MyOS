#ifndef WYZAR_NATIVE_UI_H
#define WYZAR_NATIVE_UI_H
#include <stdint.h>
#include "office_art.h"
#include "src/fs/fileinfo.h"
#include "src/gui/ui_font.h"
#include "src/gui/window_alpha.h"
#include "src/gui/wiz_icon.h"

struct NativeEvent { uint32_t type; int32_t x, y; uint32_t key, mods; int32_t delta; };
#ifndef NATIVE_HOST_TEST
static uint64_t native_call(uint64_t n, uint64_t a=0, uint64_t b=0, uint64_t c=0,
                            uint64_t d=0, uint64_t e=0) {
    register uint64_t r10 __asm__("r10")=d, r8 __asm__("r8")=e;
    uint64_t result;
    __asm__ volatile("syscall" : "=a"(result) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8)
                     : "rcx", "r11", "memory");
    return result;
}
extern "C" void* memcpy(void* dst, const void* src, unsigned long n) {
    auto* d=(uint8_t*)dst; auto* s=(const uint8_t*)src;
    for (unsigned long i=0;i<n;++i) d[i]=s[i]; return dst;
}
extern "C" void* memset(void* dst, int value, unsigned long n) {
    auto* d=(uint8_t*)dst; for (unsigned long i=0;i<n;++i) d[i]=(uint8_t)value; return dst;
}
#else
static uint64_t native_call(uint64_t, uint64_t=0, uint64_t=0, uint64_t=0, uint64_t=0, uint64_t=0);
#endif
static bool native_window_alpha(uint64_t window,uint32_t mode) {
    return (int64_t)native_call(223,window,mode)==0;
}
static uint64_t sys_open(const char* p,uint64_t f) { return native_call(2,(uint64_t)p,f); }
static void sys_close(uint64_t f) { native_call(3,f); }
static uint64_t sys_read(uint64_t f,char* b,uint64_t n) { return native_call(0,f,(uint64_t)b,n); }
static uint64_t sys_write(uint64_t f,const char* b,uint64_t n) { return native_call(1,f,(uint64_t)b,n); }
static int64_t sys_lseek(uint64_t f,int64_t n,uint64_t w) { return native_call(8,f,n,w); }
static int64_t sys_stat(const char* p,file_info* s) { return native_call(4,(uint64_t)p,(uint64_t)s); }
static int64_t sys_mkdir(const char* p,uint64_t m) { return native_call(83,(uint64_t)p,m); }
static int64_t sys_rmdir(const char* p) { return native_call(84,(uint64_t)p); }
static int64_t sys_unlink(const char* p) { return native_call(87,(uint64_t)p); }
static int64_t sys_rename(const char* p,const char* q) { return native_call(82,(uint64_t)p,(uint64_t)q); }
static int64_t sys_exchange(const char* p,const char* q) { return native_call(211,(uint64_t)p,(uint64_t)q); }
static int64_t sys_snapshot(uint64_t fd,const char* path,FileSnapshot* state){return native_call(229,0,fd,(uint64_t)path,(uint64_t)state);}
static int64_t sys_validate(uint64_t fd,const char* path,FileSnapshot* state){return native_call(229,1,fd,(uint64_t)path,(uint64_t)state);}
static int64_t sys_consume(uint64_t fd,const char* path,FileSnapshot* state){return native_call(229,2,fd,(uint64_t)path,(uint64_t)state);}
static int64_t sys_publish(const char* staged,const char* target){return native_call(229,3,(uint64_t)staged,(uint64_t)target);}
static int64_t sys_replace(const char* p,const void* b,uint64_t n) { return native_call(138,(uint64_t)p,(uint64_t)b,n); }
static int64_t sys_readdir(const char* p,uint64_t i,char* n,uint64_t* s,uint64_t* t) {
    return native_call(40,(uint64_t)p,i,(uint64_t)n,(uint64_t)s,(uint64_t)t);
}
static unsigned native_length(const char* s) { unsigned n=0; while(s[n]) ++n; return n; }
static bool native_image_file(const char* name) {
    const char* extension=nullptr;
    for(const char* p=name;*p;++p){if(*p=='/')extension=nullptr;else if(*p=='.')extension=p;}
    if(!extension)return false;
    const char* supported[]={".png",".jpg",".jpeg"};
    for(const char* candidate:supported){
        const char* p=extension;const char* q=candidate;
        bool matches=true;
        while(*p&&*q){unsigned c=(unsigned char)*p++;if(c>='A'&&c<='Z')c+=32;if(c!=(unsigned char)*q++){matches=false;break;}}
        if(matches&&!*p&&!*q)return true;
    }
    return false;
}
enum class NativeFileKind { File, Text, Code, Image, Audio, Video, Archive, Application, Word, Workbook };
static NativeFileKind native_file_kind(const char* name) {
    const char* leaf=name,*dot=nullptr;
    for(const char* p=name;*p;++p){if(*p=='/'){leaf=p+1;dot=nullptr;}else if(*p=='.')dot=p;}
    if(!dot||dot==leaf)return NativeFileKind::File;
    struct Group {NativeFileKind kind;const char* extensions;};
    const Group groups[]={
        {NativeFileKind::Image,"png jpg jpeg gif bmp webp tiff tif svg ico"},
        {NativeFileKind::Audio,"mp3 wav flac ogg opus aac m4a wma midi mid"},
        {NativeFileKind::Video,"mp4 m4v mov mkv avi webm mpg mpeg wmv ogv"},
        {NativeFileKind::Archive,"zip tar gz bz2 xz 7z rar tgz zst"},
        {NativeFileKind::Application,"wiz elf"},
        {NativeFileKind::Code,"c cpp cc h hpp py js ts html css sh ps1 rs asm s"},
        {NativeFileKind::Word,"docx"},
        {NativeFileKind::Workbook,"xlsx"},
        {NativeFileKind::Text,"txt md log cfg ini json csv xml yaml yml toml pdf rtf"}};
    for(const auto& group:groups)for(const char* p=group.extensions;*p;) {
        const char* ext=dot+1;bool matches=true;
        while(*p&&*p!=' '){unsigned c=(unsigned char)*ext;if(c>='A'&&c<='Z')c+=32;
            if(!*ext||c!=(unsigned char)*p)matches=false;if(*ext)++ext;++p;}
        if(matches&&!*ext)return group.kind;if(*p)++p;
    }
    return NativeFileKind::File;
}
static const char* native_file_type(const char* name) {
    switch(native_file_kind(name)){
        case NativeFileKind::Word:return "Word document";case NativeFileKind::Workbook:return "Excel workbook";
        case NativeFileKind::Text:return "Document";case NativeFileKind::Code:return "Source code";
        case NativeFileKind::Image:return "Image";case NativeFileKind::Audio:return "Audio";
        case NativeFileKind::Video:return "Video";case NativeFileKind::Archive:return "Archive";
        case NativeFileKind::Application:return "Wyzar app";default:return "File";
    }
}
static bool native_clipboard_set(const char* text,unsigned length){return (int64_t)native_call(217,0,(uint64_t)text,length)==0;}
static int64_t native_clipboard_get(char* text,unsigned capacity){return (int64_t)native_call(217,1,(uint64_t)text,capacity);}
static bool native_copy(char* d,unsigned cap,const char* s) {
    unsigned n=native_length(s); if(n>=cap) return false;
    for(unsigned i=0;i<=n;++i) d[i]=s[i]; return true;
}
static void native_number(uint64_t value,char* out) {
    char digits[24]; unsigned n=0,k=0;
    do { digits[n++]=(char)('0'+value%10); value/=10; } while(value);
    while(n) out[k++]=digits[--n]; out[k]=0;
}
struct NativeSurface {
    uint32_t* pixels; int w,h;
    struct Point { int x,y; };
    void rect(int x,int y,int width,int height,uint32_t color) {
        int r=x+width,b=y+height; if(x<0)x=0;if(y<0)y=0;if(r>w)r=w;if(b>h)b=h;
        for(int py=y;py<b;++py) for(int px=x;px<r;++px) pixels[py*w+px]=color;
    }
    void text(int x,int y,const char* value,uint32_t color,int right=0,int size=14) {
        ui_text_draw(pixels,w,h,w,ui_font_for_pixels(size),x,y,value,color,0,0,right?right:w,h);
    }
    void centered_text(int x,int y,int width,int height,const char* value,uint32_t color,int size=14) {
        const UiFont* font=ui_font_for_pixels(size);
        text(x+(width-ui_text_width(font,value))/2,y+(height-font->height)/2,value,color,x+width,size);
    }
    void rounded(int x,int y,int width,int height,int radius,uint32_t color) {
        for(int py=0;py<height;++py)for(int px=0;px<width;++px) {
            if(x+px<0||x+px>=w||y+py<0||y+py>=h)continue;
            unsigned coverage=0;
            for(int sy=1;sy<4;sy+=2)for(int sx=1;sx<4;sx+=2){
                int ax=px*4+sx,ay=py*4+sy,dx=0,dy=0;
                if(ax<radius*4)dx=radius*4-ax;else if(ax>(width-radius)*4)dx=ax-(width-radius)*4;
                if(ay<radius*4)dy=radius*4-ay;else if(ay>(height-radius)*4)dy=ay-(height-radius)*4;
                if(dx*dx+dy*dy<=radius*radius*16)++coverage;
            }
            auto& pixel=pixels[(y+py)*w+x+px];
            if(coverage)pixel=ui_font_blend(pixel,color,(uint8_t)(coverage*255/4));
        }
    }
    // Small vector silhouettes, sampled at four points per pixel. Coordinates
    // use a 32-unit square so the same artwork fits sidebar and file rows.
    template<unsigned count>
    void polygon(int x,int y,int size,const Point (&points)[count],uint32_t color) {
        for(int py=0;py<size;++py)for(int px=0;px<size;++px){
            if(x+px<0||x+px>=w||y+py<0||y+py>=h)continue;
            unsigned coverage=0;
            for(int sy=1;sy<4;sy+=2)for(int sx=1;sx<4;sx+=2){
                int ax=(px*4+sx)*32,ay=(py*4+sy)*32;bool inside=false;
                for(unsigned i=0,j=count-1;i<count;j=i++){
                    int xi=points[i].x*size*4,yi=points[i].y*size*4;
                    int xj=points[j].x*size*4,yj=points[j].y*size*4;
                    if((yi>ay)!=(yj>ay)) {
                        int64_t cross=(int64_t)(xj-xi)*(ay-yi),edge=(int64_t)(ax-xi)*(yj-yi);
                        if((yj>yi&&edge<cross)||(yj<yi&&edge>cross))inside=!inside;
                    }
                }
                if(inside)++coverage;
            }
            auto& pixel=pixels[(y+py)*w+x+px];
            if(coverage)pixel=ui_font_blend(pixel,color,(uint8_t)(coverage*255/4));
        }
    }
    void line(int x0,int y0,int x1,int y1,uint32_t color) {
        int dx=x1>x0?x1-x0:x0-x1,dy=y1>y0?y1-y0:y0-y1;
        int sx=x0<x1?1:-1,sy=y0<y1?1:-1,error=dx-dy;
        for(;;){rect(x0,y0,1,1,color);if(x0==x1&&y0==y1)break;int e=error*2;
            if(e>-dy){error-=dy;x0+=sx;}if(e<dx){error+=dx;y0+=sy;}}
    }
    void folder(int x,int y,int size=28) {
        static const Point back[]={{2,7},{3,4},{12,4},{17,8},{29,8},{30,10},{29,26},{3,26}};
        static const Point tab[]={{4,6},{12,6},{16,10},{28,10},{28,24},{4,24}};
        static const Point face[]={{1,12},{31,12},{28,27},{3,27}};
        static const Point highlight[]={{2,12},{30,12},{29,14},{2,14}};
        static const Point shade[]={{4,25},{28,25},{28,27},{3,27}};
        polygon(x,y,size,back,0xffa77332);polygon(x,y,size,tab,0xffdfb362);
        polygon(x,y,size,face,0xffe9bd70);polygon(x,y,size,highlight,0xffffdc99);
        polygon(x,y,size,shade,0xffc79549);
    }
    void trash(int x,int y,int size=24,bool full=false) {
        // Match folder artwork: a few shaded planes in the same 32-unit grid.
        // Neutral grays keep this independent of the selection/accent color.
        static const Point outline[]={{6,10},{26,10},{24,28},{21,30},{11,30},{8,28}};
        static const Point face[]={{8,12},{24,12},{22,27},{20,28},{12,28},{10,27}};
        static const Point light[]={{8,12},{13,12},{14,28},{12,28},{10,27}};
        static const Point side[]={{21,12},{24,12},{22,27},{20,28},{18,28}};
        static const Point foot[]={{10,26},{22,26},{22,28},{20,29},{12,29},{10,28}};
        static const Point rib_left[]={{13,15},{14,15},{15,25},{14,25}};
        static const Point rib_right[]={{18,15},{19,15},{18,25},{17,25}};
        static const Point opening[]={{6,10},{10,8},{22,8},{26,10},{24,13},{8,13}};
        static const Point paper_back[]={{10,11},{9,5},{15,3},{19,10},{17,13}};
        static const Point paper_front[]={{16,11},{20,5},{24,7},{23,13},{18,14}};
        static const Point fold[]={{20,5},{21,9},{24,7}};
        polygon(x,y,size,outline,0xff626262);
        polygon(x,y,size,face,0xffb9b9b9);polygon(x,y,size,light,0xffd1d1d1);
        polygon(x,y,size,side,0xff909090);polygon(x,y,size,foot,0xff7e7e7e);
        polygon(x,y,size,rib_left,0xff969696);polygon(x,y,size,rib_right,0xff888888);
        polygon(x,y,size,opening,0xff555555);
        if(full){
            polygon(x,y,size,paper_back,0xffc7c7c7);polygon(x,y,size,paper_front,0xffeeeeee);
            polygon(x,y,size,fold,0xffa9a9a9);
            const Point rim[]={{6,10},{9,12},{23,12},{26,10},{25,13},{23,14},{9,14},{7,13}};
            polygon(x,y,size,rim,0xffd1d1d1);
            return;
        }
        // Only the empty bin has a lid; paper distinguishes the open full bin.
        const Point lid[]={{4,8},{8,6},{24,6},{28,8},{27,11},{5,11}};
        const Point lid_top[]={{5,8},{9,6},{23,6},{27,8},{24,9},{8,9}};
        const Point lid_edge[]={{5,9},{27,9},{27,11},{5,11}};
        const Point handle[]={{11,6},{11,3},{13,2},{19,2},{21,3},{21,6},{19,6},{19,4},{13,4},{13,6}};
        polygon(x,y,size,lid,0xff777777);polygon(x,y,size,lid_top,0xffdedede);
        polygon(x,y,size,lid_edge,0xffa7a7a7);polygon(x,y,size,handle,0xffcecece);
    }
    void external_disk(int x,int y,int size=28) {
        static const Point connector[]={{10,2},{22,2},{22,14},{10,14}};
        static const Point metal[]={{11,3},{21,3},{21,13},{11,13}};
        static const Point metal_light[]={{11,3},{13,3},{13,12},{11,12}};
        static const Point contact_left[]={{13,5},{15,5},{15,8},{13,8}};
        static const Point contact_right[]={{17,5},{19,5},{19,8},{17,8}};
        static const Point outline[]={{8,11},{24,11},{26,13},{26,27},{23,30},{9,30},{6,27},{6,13}};
        static const Point body[]={{9,12},{23,12},{25,14},{25,26},{22,29},{10,29},{7,26},{7,14}};
        static const Point highlight[]={{9,12},{23,12},{25,14},{8,14},{7,16},{7,14}};
        static const Point sheen[]={{8,15},{10,15},{10,25},{8,25}};
        static const Point side[]={{23,15},{25,14},{25,26},{22,29},{21,27},{23,25}};
        static const Point bottom[]={{8,26},{11,27},{21,27},{23,26},{22,29},{10,29}};
        static const Point light[]={{14,21},{18,21},{18,23},{14,23}};
        polygon(x,y,size,connector,0xff69768c);polygon(x,y,size,metal,0xffccd5e1);
        polygon(x,y,size,metal_light,0xffedf2f7);
        polygon(x,y,size,contact_left,0xff68758b);polygon(x,y,size,contact_right,0xff68758b);
        polygon(x,y,size,outline,0xff53496f);polygon(x,y,size,body,0xff9787c4);
        polygon(x,y,size,highlight,0xffc9bbec);polygon(x,y,size,sheen,0xffb2a1db);
        polygon(x,y,size,side,0xff6c5e94);polygon(x,y,size,bottom,0xff7c69aa);
        polygon(x,y,size,light,0xffedc985);
    }
    void wizard(int x,int y,int size=28) {
        wiz_icon_layers<Point>([&](const auto& points,uint32_t color){polygon(x,y,size,points,color);});
    }
    void document(int x,int y,uint32_t accent=0xff8598b5,int size=28) {
        auto scaled_rect=[&](int left,int top,int width,int height,uint32_t color){
            rect(x+left*size/28,y+top*size/28,
                 (left+width)*size/28-left*size/28,(top+height)*size/28-top*size/28,color);
        };
        scaled_rect(4,2,19,25,0xffd9e1ed);scaled_rect(17,2,6,6,0xff9eacc1);
        scaled_rect(7,12,12,2,accent);scaled_rect(7,17,12,2,accent);scaled_rect(7,22,8,2,accent);
    }
    void office_icon(bool ledger,int x,int y,int size){
        const auto pixels=ledger?office_art::ledger:office_art::quill;
        const auto palette=ledger?office_art::ledger_colors:office_art::quill_colors;
        for(int py=0;py<size;++py)for(int px=0;px<size;++px){
            if(x+px<0||y+py<0||x+px>=w||y+py>=h)continue;
            uint32_t c=palette[pixels[(2*py+1)*16/size][(2*px+1)*16/size]];
            uint32_t& dest=this->pixels[(y+py)*w+x+px];
            if(c>>24)dest=ui_font_blend(dest,c,c>>24);
        }
    }
    void file_icon(const char* name,int x,int y,int size=28) {
        auto kind=native_file_kind(name);
        if(kind==NativeFileKind::Image){image_file(x,y,size);return;}
        if(kind==NativeFileKind::Application){wizard(x,y,size);return;}
        if(kind==NativeFileKind::Word||kind==NativeFileKind::Workbook){
            office_icon(kind==NativeFileKind::Workbook,x,y,size);return;
        }
        if(kind==NativeFileKind::Text){document(x,y,0xff8598b5,size);return;}
        uint32_t accent=kind==NativeFileKind::Audio?0xffb99aea:kind==NativeFileKind::Video?0xffed9caa:
            kind==NativeFileKind::Archive?0xffe7b96e:kind==NativeFileKind::Code?0xff80c9b5:0xffa3afc3;
        const Point page[]={{6,2},{21,2},{27,8},{27,30},{6,30}};
        const Point fold[]={{21,2},{21,8},{27,8}};
        const Point badge[]={{3,13},{25,13},{25,29},{3,29}};
        polygon(x,y,size,page,0xffdde3ee);polygon(x,y,size,fold,0xff9eacc1);
        polygon(x,y,size,badge,accent);
        const uint32_t ink=0xff242536;
        if(kind==NativeFileKind::Video){const Point play[]={{11,16},{11,26},{20,21}};polygon(x,y,size,play,ink);}
        else if(kind==NativeFileKind::Audio){
            const Point note[]={{12,17},{21,15},{21,24},{18,26},{16,24},{18,22},{19,22},{19,18},{14,19},{14,26},{11,28},{8,26},{10,24},{12,24}};
            polygon(x,y,size,note,ink);
        }else if(kind==NativeFileKind::Code){
            const Point left[]={{11,16},{13,18},{9,21},{13,24},{11,26},{5,21}};
            const Point right[]={{18,16},{24,21},{18,26},{16,24},{20,21},{16,18}};
            polygon(x,y,size,left,ink);polygon(x,y,size,right,ink);
        }else if(kind==NativeFileKind::Archive){
            const Point zip[]={{12,13},{15,13},{15,16},{18,16},{18,19},{15,19},{15,22},{18,22},{18,25},{15,25},{15,28},{12,28},{12,25},{15,25},{15,22},{12,22},{12,19},{15,19},{15,16},{12,16}};
            polygon(x,y,size,zip,ink);
        }else {const Point mark[]={{12,17},{16,17},{16,25},{12,25}};polygon(x,y,size,mark,ink);}
    }
    void image_file(int x,int y,int size=28) {
        static const Point frame[]={{2,4},{30,4},{30,28},{2,28}};
        static const Point sky[]={{4,6},{28,6},{28,26},{4,26}};
        static const Point far[]={{4,24},{13,12},{23,26},{4,26}};
        static const Point near[]={{13,26},{23,16},{28,22},{28,26}};
        static const Point sun[]={{23,8},{25,9},{26,11},{25,13},{23,14},{21,13},{20,11},{21,9}};
        polygon(x,y,size,frame,0xffd2dbee);polygon(x,y,size,sky,0xff699fd1);
        polygon(x,y,size,sun,0xffffde8c);polygon(x,y,size,far,0xffd2ebe9);
        polygon(x,y,size,near,0xff63a08d);
    }
};
struct NativeWindowInfo { uint32_t width,height,pitch,reserved;uint64_t buffer; };
static bool native_enable_resize(uint64_t win,int min_width,int min_height,NativeSurface& surface,bool start_maximized=false) {
    uint64_t pixels=native_call(206,win,min_width,min_height,start_maximized);
    if(!pixels||pixels==(uint64_t)-1)return false;
    surface.pixels=(uint32_t*)pixels;return true;
}
static bool native_accept_resize(uint64_t win,NativeSurface& surface) {
    uint64_t pixels=native_call(207,win);if(!pixels||pixels==(uint64_t)-1)return false;
    NativeWindowInfo info{};if((int64_t)native_call(208,win,(uint64_t)&info)!=0)return false;
    surface.pixels=(uint32_t*)info.buffer;surface.w=info.width;surface.h=info.height;return true;
}

// Draw inside the control so the ring survives clipping at a pane edge.
static inline void native_focus_ring(NativeSurface& s,int x,int y,int w,int h){
    if(w<6||h<6)return;
    for(int i=0;i<3;++i){
        uint32_t color=i==0?0xff251e39:0xffdfcaff;
        s.rect(x+i,y+i,w-i*2,1,color);
        s.rect(x+i,y+h-i-1,w-i*2,1,color);
        s.rect(x+i,y+i,1,h-i*2,color);
        s.rect(x+w-i-1,y+i,1,h-i*2,color);
    }
}
#endif
