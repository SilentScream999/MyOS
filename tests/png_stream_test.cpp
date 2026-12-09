#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include <chrono>
#define NATIVE_HOST_TEST
#include "user/png_stream.h"
#include "src/gui/desktop_protocol.h"
static uint64_t native_call(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t){return -1;}
static bool sink(void* context,const uint8_t* bytes,unsigned size){auto& v=*(std::vector<uint8_t>*)context;v.insert(v.end(),bytes,bytes+size);return true;}
static bool fail(void*,const uint8_t*,unsigned){return false;}
static PngStream writer;
int main(int argc,char** argv){
    assert(argc==2);WallpaperConfig c{};
    assert(wallpaper_config_parse("/home/pic.png\n",14,c)&&c.mode==WALL_STRETCH);
    assert(wallpaper_config_parse("/home/a.png\nfit\n",16,c)&&c.mode==WALL_FIT);
    assert(!wallpaper_config_parse("/home/a.png\nunknown\n",20,c));
    assert(!wallpaper_config_parse("relative\n",9,c));
    auto fit=wallpaper_layout(4,2,4,4,WALL_FIT);assert(fit.x==0&&fit.y==1&&fit.w==4&&fit.h==2);
    auto fill=wallpaper_layout(4,2,4,4,WALL_FILL);assert(fill.x==-2&&fill.y==0&&fill.w==8&&fill.h==4);
    auto center=wallpaper_layout(2,2,4,4,WALL_CENTER);assert(center.x==1&&center.y==1);
    uint32_t small[]={0xffff0000,0xff00ff00,0xff0000ff,0xffffffff};
    assert(wallpaper_pixel(small,2,2,center,0,0)==0xff171d30);
    assert(wallpaper_pixel(small,2,2,center,1,1)==small[0]);
    std::vector<uint32_t> pixels(1920*1080);for(unsigned y=0;y<1080;++y)for(unsigned x=0;x<1920;++x)pixels[y*1920+x]=0xff000000|((x*17u+y*31u)&0xffffff);
    for(unsigned variant=0;variant<2;++variant){std::vector<uint8_t> png;
        unsigned x=variant?17:0,y=variant?19:0,w=variant?303:1920,h=variant?209:1080;
        assert(writer.begin(pixels.data(),1920,1080,x,y,w,h,sink,&png));unsigned steps=0;uint64_t peak=0;
        for(;;){auto before=writer.done;auto start=std::chrono::steady_clock::now();int rc=writer.step();
            auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();if((uint64_t)ns>peak)peak=ns;
            assert(writer.done-before<=8192&&rc>=0);++steps;if(!rc)break;}
        char path[512];snprintf(path,sizeof(path),"%s/%s.png",argv[1],variant?"region":"desktop");FILE* f=fopen(path,"wb");assert(f);assert(fwrite(png.data(),1,png.size(),f)==png.size());fclose(f);
        printf("PASS: %s PNG: %u bounded steps, peak host step %llu us\n",variant?"region":"desktop",steps,(unsigned long long)(peak/1000));
    }
    assert(!writer.begin(pixels.data(),1920,1080,1910,0,20,20,sink,nullptr));
    assert(!writer.begin(pixels.data(),1920,1080,0,0,1,1,fail,nullptr));
}
