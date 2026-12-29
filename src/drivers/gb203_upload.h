#pragma once
#include "gb203_damage.h"
#include <emmintrin.h>

namespace nvidia::gr {
// Visible pixels only. All bounds are half open. A zero height is empty.
struct UploadRect {
    unsigned x,y,width,height;
    unsigned pixels() const { return width*height; }
    bool valid() const {
        return x<damage::width && y<damage::height && width && height &&
               width<=damage::width-x && height<=damage::height-y;
    }
    void merge(UploadRect other) {
        if (!other.height) return;
        if (!height) { *this=other; return; }
        const unsigned r=x+width>other.x+other.width?x+width:other.x+other.width;
        const unsigned b=y+height>other.y+other.height?y+height:other.y+other.height;
        if (other.x<x) x=other.x;
        if (other.y<y) y=other.y;
        width=r-x;height=b-y;
    }
    void add(unsigned l,unsigned r,unsigned row) { merge({l,row,r-l,1}); }
};

// Trim the same exact row boundaries for the initial scan and the tile
// planner. Never read outside the submitted span, including partial tiles.
static inline void trim_unchanged(const uint32_t* a,const uint32_t* b,unsigned& l,unsigned& r) {
    auto equal4=[&](unsigned x){
        const auto lhs=_mm_loadu_si128((const __m128i*)(a+x));
        const auto rhs=_mm_loadu_si128((const __m128i*)(b+x));
        return _mm_movemask_epi8(_mm_cmpeq_epi32(lhs,rhs))==0xffff;
    };
    if(l>=r)return;
    if(a[l]==b[l]){
        while(r-l>=4 && equal4(l))l+=4;
        while(l<r && a[l]==b[l])++l;
    }
    if(l<r && a[r-1]==b[r-1]){
        while(r-l>=4 && equal4(r-4))r-=4;
        while(l<r && a[r-1]==b[r-1])--r;
    }
}

// For large repeated bands, upload a short seed then copy retired rows
// within the private packed surface. Check every byte, including overlays.
// Keep the two longest runs so a cursor need not defeat the whole band.
struct RowRuns {
    static constexpr unsigned seed=32,minimum=256*1024;
    // Two runs, each with a seed and at most six doublings to cover
    // 1440 rows. Up to three ordinary uploads fill the gaps.
    static constexpr unsigned max_commands=2*(1+6)+3;
    static_assert((seed<<6)>=damage::height);
    UploadRect runs[2]{};
    static bool equal(const uint32_t* a,const uint32_t* b,unsigned n) {
        if (!n || a[0]!=b[0] || a[n-1]!=b[n-1]) return false;
        unsigned x=0;
        for(;x+16<=n;x+=16) {
            auto diff=[&](unsigned k){
                return _mm_xor_si128(_mm_loadu_si128((const __m128i*)(a+x+k)),
                                     _mm_loadu_si128((const __m128i*)(b+x+k)));
            };
            const auto v=_mm_or_si128(_mm_or_si128(diff(0),diff(4)),_mm_or_si128(diff(8),diff(12)));
            if (_mm_movemask_epi8(_mm_cmpeq_epi32(v,_mm_setzero_si128()))!=0xffff) return false;
        }
        for(;x<n;++x)if(a[x]!=b[x])return false;
        return true;
    }
    static RowRuns find(UploadRect rect,const uint32_t* src) {
        RowRuns result{};
        if (!rect.valid() || rect.pixels()<minimum) return result;
        const auto end=rect.y+rect.height;
        for(unsigned y=rect.y;y<end;) {
            const unsigned first=y++;
            const auto* row=src+first*damage::stride+rect.x;
            while (y<end && equal(row,src+y*damage::stride+rect.x,rect.width))++y;
            const UploadRect run{rect.x,first,rect.width,y-first};
            if(run.pixels()<minimum || run.height<=seed)continue;
            if(run.height>result.runs[0].height){
                result.runs[1]=result.runs[0];
                result.runs[0]=run;
            }else if(run.height>result.runs[1].height)result.runs[1]=run;
        }
        if(result.runs[1].height && result.runs[1].y<result.runs[0].y){
            auto tmp=result.runs[1];result.runs[1]=result.runs[0];result.runs[0]=tmp;
        }
        return result;
    }
    template<class Send>
    bool submit(UploadRect rect,Send send) const {
        unsigned cursor=rect.y;
        for(auto run:runs){
            if (!run.height)break;
            // A zero distance means host input. A positive distance
            // reads exactly that many rows above the destination.
            if(cursor<run.y && !send({rect.x,cursor,rect.width,run.y-cursor},0))return false;
            if(!send({run.x,run.y,run.width,seed},0))return false;
            unsigned ready=seed;
            while(ready<run.height){
                const auto remain=run.height-ready,n=remain<ready?remain:ready;
                if(!send({run.x,run.y+ready,run.width,n},ready))return false;
                ready+=n;
            }
            cursor=run.y+run.height;
        }
        const auto end=rect.y+rect.height;
        return cursor==end || send({rect.x,cursor,rect.width,end-cursor},0);
    }
};

struct UploadPlan {
    static constexpr unsigned limit=4,side=8;
    static constexpr unsigned tile_w=damage::width/side,tile_h=damage::height/side;
    static_assert(side*tile_w==damage::width && side*tile_h==damage::height);
    UploadRect rect[limit]{};
    unsigned count=1,pixels=0,baseline=0;

    // Use the 11K plan for small transfers. For larger bounds, recompute
    // exact edges per tile so even disjoint edits on one row can separate.
    // Caller has validated the row bounds and trimmed the whole rectangle.
    static UploadPlan make(UploadRect whole,const UploadRect halves[2],
                           const damage::Rows& rows,const uint32_t* src,const uint32_t* prior,bool all=false) {
        UploadPlan plan{};
        plan.rect[0]=whole;
        const unsigned pair=halves[0].pixels()+halves[1].pixels();
        if (halves[0].height && halves[1].height && whole.pixels()>=pair+65536) {
            plan.count=2;
            plan.rect[0]=halves[0];plan.rect[1]=halves[1];
        }
        plan.pixels=plan.baseline=plan.count==2?pair:whole.pixels();
        if (plan.baseline<131072) return plan;

        UploadRect tiles[side][side]{};
        for (unsigned y=whole.y;y<whole.y+whole.height;++y) {
            const unsigned right=!all && rows.right[y]<whole.x+whole.width ? rows.right[y] : whole.x+whole.width;
            unsigned x=!all && rows.left[y]>whole.x ? rows.left[y] : whole.x;
            const auto base=y*damage::stride;
            while (x<right) {
                const unsigned col=x/tile_w,edge=(col+1)*tile_w;
                const unsigned next=right<edge ? right : edge;
                unsigned l=x,r=next;
                trim_unchanged(src+base,prior+base,l,r);
                if (l<r) tiles[y/tile_h][col].add(l,r,y);
                x=next;
            }
        }

        // Choose the most profitable cut at each step. A cut never bisects
        // a tile, and each child shrinks to its actual changed pixels.
        UploadPlan candidate{};
        candidate.rect[0]=whole;
        candidate.pixels=whole.pixels();
        candidate.baseline=plan.baseline;
        while (candidate.count<limit) {
            unsigned best=0,selected=0;
            UploadRect first{},second{};
            for (unsigned i=0;i<candidate.count;++i) {
                const auto area=candidate.rect[i];
                if (area.pixels()<=best) continue;
                UploadRect bands[2][side]{};
                for (unsigned y=area.y/tile_h;y<=(area.y+area.height-1)/tile_h;++y)
                    for (unsigned x=area.x/tile_w;x<=(area.x+area.width-1)/tile_w;++x) {
                        bands[0][y].merge(tiles[y][x]);
                        bands[1][x].merge(tiles[y][x]);
                    }
                for (auto& axis:bands) {
                    UploadRect suffix[side]{},left{};
                    suffix[side-1]=axis[side-1];
                    for (unsigned k=side-1;k;--k) {
                        suffix[k-1]=suffix[k];suffix[k-1].merge(axis[k-1]);
                    }
                    for (unsigned k=1;k<side;++k) {
                        left.merge(axis[k-1]);
                        const auto right=suffix[k];
                        if (!left.height || !right.height) continue;
                        const unsigned cost=left.pixels()+right.pixels();
                        if (cost>=area.pixels() || area.pixels()-cost<=best) continue;
                        best=area.pixels()-cost;selected=i;first=left;second=right;
                    }
                }
            }
            if (best<(candidate.count==1?65536u:131072u)) break;
            candidate.rect[selected]=first;
            candidate.rect[candidate.count++]=second;
            candidate.pixels-=best;
        }
        return candidate.pixels<plan.pixels ? candidate : plan;
    }

    // A saved desktop can be many frames old. Even pixels outside this
    // frame's damage must match or be patched before the shader can run.
    static UploadPlan corrections(UploadRect area,const uint32_t* src,const uint32_t* saved) {
        UploadRect whole{},halves[2]{};
        for(unsigned y=area.y;y<area.y+area.height;++y){
            unsigned l=area.x,r=l+area.width;
            trim_unchanged(src+y*damage::stride,saved+y*damage::stride,l,r);
            if(l<r){
                whole.add(l,r,y);
                halves[y>=damage::height/2].add(l,r,y);
            }
        }
        if(!whole.height){
            UploadPlan empty{};empty.count=0;
            return empty;
        }
        static constexpr damage::Rows unused{};
        return make(whole,halves,unused,src,saved,true);
    }
};
}
