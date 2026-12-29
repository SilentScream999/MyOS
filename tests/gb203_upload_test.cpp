#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>
#include "../src/drivers/gb203_upload.h"

using namespace nvidia;
using namespace nvidia::gr;
static constexpr auto w=damage::width,h=damage::height,pitch=damage::stride;
static uint32_t src[h*pitch],prior[h*pitch];
static damage::Rows rows{};
static UploadRect full{},half[2]{};
static std::vector<unsigned> marks;
static void mark(unsigned x,unsigned y) {
    assert(x<w && y<h);
    src[y*pitch+x]=1;
    marks.push_back(y*pitch+x);
    full.add(x,x+1,y);
    half[y>=h/2].add(x,x+1,y);
    rows.add(x,x+1,y);
}
static UploadPlan check() {
    auto plan=UploadPlan::make(full,half,rows,src,prior);
    assert(plan.count && plan.count<=4 && plan.pixels<=plan.baseline && plan.baseline<=full.pixels());
    unsigned pixels=0;
    for (unsigned i=0;i<plan.count;++i) {
        auto a=plan.rect[i];
        assert(a.valid());
        pixels+=a.pixels();
        for (unsigned j=0;j<i;++j) {
            auto b=plan.rect[j];
            assert(a.x+a.width<=b.x || b.x+b.width<=a.x ||
                   a.y+a.height<=b.y || b.y+b.height<=a.y);
        }
    }
    assert(plan.pixels==pixels);
    for (auto pos:marks) {
        const unsigned x=pos%pitch,y=pos/pitch;
        unsigned hits=0;
        for (unsigned i=0;i<plan.count;++i) {
            auto r=plan.rect[i];
            hits+=x>=r.x && y>=r.y && x<r.x+r.width && y<r.y+r.height;
        }
        assert(hits==1);
        src[pos]=0;
    }
    marks.clear();rows={};full=half[0]=half[1]={};
    return plan;
}
int main() {
    // Exhaust short unaligned and empty spans, both ends and every tail.
    for(unsigned start=0;start<8;++start)for(unsigned end=start;end<=37;++end){
        for(unsigned first=start;first<=end;++first)for(unsigned last=first;last<=end;++last){
            uint32_t a[37]{},b[37]{};
            if(first<last){a[first]=1;a[last-1]=0x80000000u;}
            unsigned l=start,r=end;
            trim_unchanged(a,b,l,r);
            assert(l==(first==last?end:first) && r==(first==last?end:last));
        }
    }
    for (unsigned y=0;y<400;++y) { mark(0,y);mark(w-1,y); }
    auto stripes=check();
    assert(stripes.count==2 && stripes.pixels==800 && stripes.baseline==400*w);
    for (unsigned y:{0u,h-1}) for (unsigned x:{0u,w-1}) mark(x,y);
    assert(check().pixels==2*w); // the original two-row plan is already cheap
    for (unsigned i=0;i<100;++i) for (unsigned x:{0u,w-1}) {mark(x,i);mark(x,h-1-i);}
    auto corners=check();
    // Combining the two vertical runs per column costs only 1,240
    // clean pixels. Do not spend two extra commands to remove them.
    assert(corners.count==2 && corners.pixels==2*h);
    for (unsigned y=0;y<100;++y) for (unsigned x=0;x<120;++x)
        for (unsigned col:{x,w-1-x}) {mark(col,y);mark(col,h-1-y);}
    auto blocks=check();
    assert(blocks.count==4 && blocks.pixels==4*120*100);
    mark(319,179);mark(320,180);
    assert(check().count==1);
    mark(w-1,h-1);mark(0,0);
    assert(check().pixels==2);
    for(unsigned y=0;y<h;++y) {
        mark(0,y);mark(w-1,y);
        for(unsigned x=0;x<w;++x) src[y*pitch+x]=1;
    }
    auto dense=check();
    assert(dense.count==1 && dense.pixels==w*h);
    memset(src,0,sizeof(src));
    // A one-pixel overlay must survive even when it only changes alpha.
    // Simulate every retired source read, including non-power-of-two tails.
    for(unsigned offset: {1u,15u,16u,31u,32u,1023u,2500u,2534u}){
        UploadRect box{7,11,2535,1379};
        for(unsigned y=11;y<1390;++y)for(unsigned x=7;x<2542;++x)
            src[y*pitch+x]=x*15343;
        src[740*pitch+7+offset]^=0x80000000u;
        auto rr=RowRuns::find(box,src);
        assert(rr.runs[0].height==729 && rr.runs[1].height==649);
        unsigned commands=0,cursor=11,host=0;
        assert(rr.submit(box,[&](UploadRect r,unsigned distance){
            assert(r.valid() && r.y==cursor && r.x==7 && r.width==2535);
            assert(!distance || (distance>=r.height && distance<=cursor-11));
            if(!distance)host+=r.height;
            ++commands;cursor+=r.height;
            for(unsigned i=r.y;i<cursor;++i){
                const auto* from=distance?prior+(i-distance)*pitch:src+i*pitch;
                memcpy(prior+i*pitch+r.x,from+r.x,r.width*4);
            }
            return true;
        }));
        assert(commands<=RowRuns::max_commands && cursor==1390 && host==2*RowRuns::seed+1);
        assert(!memcmp(src,prior,sizeof(src)));
        memset(src,0,sizeof(src));memset(prior,0,sizeof(prior));
    }
    for(unsigned y=0;y<h;++y)src[y*pitch+719]=y;
    assert(!RowRuns::find({0,0,w,h},src).runs[0].height);
    memset(src,0,sizeof(src));
    // The saved backdrop predates the current damage map. Its corrections
    // must include arbitrary stale pixels, even on entirely clean rows.
    std::mt19937 edits(5080);
    const UploadRect region{11,27,w-19,h-50};
    assert(!UploadPlan::corrections(region,src,prior).count);
    for(unsigned run=0;run<40;++run) {
        for(unsigned i=0;i<=run;++i){
            const auto x=region.x+edits()%region.width,y=region.y+edits()%region.height;
            src[y*pitch+x]^=0x80000000u;
        }
        auto fix=UploadPlan::corrections(region,src,prior);
        assert(fix.count<=UploadPlan::limit && fix.pixels<=region.pixels());
        for(unsigned i=0;i<fix.count;++i) {
            auto r=fix.rect[i];
            assert(r.valid() && r.x>=region.x && r.y>=region.y &&
                   r.x+r.width<=region.x+region.width && r.y+r.height<=region.y+region.height);
            for(unsigned y=r.y;y<r.y+r.height;++y)
                memcpy(prior+y*pitch+r.x,src+y*pitch+r.x,r.width*4);
        }
        assert(!memcmp(src,prior,sizeof(src)));
    }
    memset(src,0,sizeof(src));memset(prior,0,sizeof(prior));
    std::mt19937 rng(5080);
    for(unsigned i=0;i<512;++i) {
        unsigned n=1+rng()%150;
        for (unsigned j=0;j<n;++j) mark(rng()%w,rng()%h);
        if (i%3==0) rows.full();
        check();
    }
    puts("12E.2 upload plans passed for edges, stripes, corners, dense pixels and 512 randomized damage sets");
}
