#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#define NATIVE_HOST_TEST
#include "../user/image_viewer.cpp"
static std::map<std::string,std::vector<uint8_t>> files;
static std::string reading;
static uint64_t offset;
static bool fail_read;
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t,uint64_t){
    switch(n){
    case 4:if(!files.count((char*)a))return -1;*(file_info*)b={};((file_info*)b)->type=1;((file_info*)b)->size=files[(char*)a].size();return 0;
    case 2:if(!files.count((char*)a))return -1;reading=(char*)a;offset=0;return 10;
    case 0:{if(fail_read)return -1;auto& bytes=files[reading];uint64_t count=c;
        if(count>7)count=7;if(count>bytes.size()-offset)count=bytes.size()-offset;
        memcpy((void*)b,bytes.data()+offset,(size_t)count);offset+=count;return count;}
    case 3:case 201:return 0;
    default:return -1;
    }
}
static std::vector<uint8_t> read(const std::string& path){std::ifstream in(path,std::ios::binary);assert(in.good());return {(std::istreambuf_iterator<char>(in)),{}};}
static void capture(const std::string& filename){
    std::ofstream out(filename,std::ios::binary);out<<"P6\n"<<surface.w<<" "<<surface.h<<"\n255\n";
    for(int i=0;i<surface.w*surface.h;++i){auto p=surface.pixels[i];char rgb[]={(char)(p>>16),(char)(p>>8),(char)p};out.write(rgb,3);}
}
int main(int argc,char** argv){
    assert(argc==4);std::vector<uint32_t> pixels(800*560);surface={pixels.data(),800,560};
    render();capture(std::string(argv[3])+"-empty.ppm");
    files["/home/alpha.png"]=read(std::string(argv[1])+"/alpha.png");
    files["/home/photo.jpg"]=read(argv[2]);files["/home/bad.png"]={1,2,3};
    assert(load("/home/alpha.png")&&picture.width==2&&picture.height==1&&fit);
    auto* original=picture.pixels;
    assert(!load("/home/bad.png")&&picture.pixels==original);
    assert(!load("relative.png")&&picture.pixels==original);
    fail_read=true;assert(!load("/home/photo.jpg")&&picture.pixels==original);fail_read=false;
    handle_event({5,0,0,'1',0,0});assert(!fit&&zoom==100);
    for(int i=0;i<40;++i)zoom_by(1);assert(zoom==800);
    for(int i=0;i<40;++i)zoom_by(-1);assert(zoom==10);
    handle_event({5,0,0,'f',0,0});assert(fit);
    assert(load("/home/photo.jpg"));render();
    handle_event({5,0,0,'1',0,0});zoom=800;pan_x=999999;pan_y=-999999;auto r=view_rect();
    assert(r.w==(int)picture.width*8&&pan_x<999999&&pan_y>-999999);
    handle_event({1,200,200,1,0,0});assert(dragging);
    handle_event({3,180,190,0,0,0});handle_event({2,180,190,1,0,0});assert(!dragging);
    fit=true;pan_x=pan_y=0;render();
    capture(argv[3]);
    image_free(&picture);
    // A screenshot can have single-pixel strokes between original samples.
    // At Fit, average every covered source pixel instead of dropping the stroke.
    picture={1200,600,(uint32_t*)image_allocate(1200*600*4)};
    assert(picture.pixels);
    for(unsigned y=0;y<picture.height;++y)for(unsigned x=0;x<picture.width;++x)
        picture.pixels[y*picture.width+x]=(x&1)?0xffffffff:0xff000000;
    surface={pixels.data(),624,404};fit=true;pan_x=pan_y=0;
    r=view_rect();assert(r.w==600&&r.h==300);
    render();
    assert(surface.pixels[r.y*surface.w+r.x]==0xff808080);
    assert(surface.pixels[(r.y+299)*surface.w+r.x+599]==0xff808080);
    handle_event({5,0,0,'1',0,0});r=view_rect();render();
    const int center=surface.w/2,y=surface.h/2;
    assert(surface.pixels[y*surface.w+center]==0xff000000);
    assert(surface.pixels[y*surface.w+center+1]==0xffffffff);
    image_deallocate(picture.pixels);picture={};
    // Bilinear enlargement blends premultiplied RGBA, including the edges.
    picture={2,1,(uint32_t*)image_allocate(8)};
    assert(picture.pixels);
    picture.pixels[0]=0xffff0000;picture.pixels[1]=0;
    fit=false;zoom=200;pan_x=pan_y=0;
    r=view_rect();render();
    assert(surface.pixels[r.y*surface.w+r.x]==0xffff0000);
    assert(surface.pixels[r.y*surface.w+r.x+1]==image_over(0xff8a8b93,0xbfbf0000));
    assert(surface.pixels[r.y*surface.w+r.x+2]==image_over(0xff8a8b93,0x40400000));
    assert(surface.pixels[r.y*surface.w+r.x+3]==0xff8a8b93);
    // Non-integer reduction uses fractional coverage on both edge pixels.
    const auto area=sample_axis(1,5,3);
    assert(area.first==1&&area.last==3&&area.weight(1)==1&&area.weight(2)==3&&area.weight(3)==1);
    image_deallocate(picture.pixels);picture={};
    // Repeated replacement and failed decodes must return scratch to the arena.
    for(int i=0;i<100;++i){assert(load("/home/alpha.png"));assert(!load("/home/bad.png"));assert(load("/home/photo.jpg"));}
    image_free(&picture);
    assert(native_image_heap.head&&native_image_heap.head->free&&!native_image_heap.head->next);
    assert(native_image_heap.committed<48ull*1024*1024);
    void* full=image_allocate(48ull*1024*1024-sizeof(decltype(native_image_heap)::Block));assert(full);assert(!image_allocate(16));image_deallocate(full);
    puts("Image Viewer load, failure preservation, zoom, pan and arena lifetime passed.");
}
