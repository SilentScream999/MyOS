#pragma once
#include <stdint.h>

// The cache contains one complete Start bitmap. A new hover must undo
// the last *painted* hover, even if multiple input events were coalesced.
struct StartMenuRepair {
    struct Band { int top,bottom; }; // half-open
    Band bands[3]{};
    unsigned count=0;
    void add(int top,int bottom) {
        for(unsigned i=0;i<count;){
            const auto b=bands[i];
            if(bottom<b.top || top>b.bottom){++i;continue;}
            if(top>b.top)top=b.top;
            if(bottom<b.bottom)bottom=b.bottom;
            bands[i]=bands[--count];
        }
        bands[count++]={top,bottom};
    }
    bool plan(int old_hover,int hover,int first,int rows,int list_top,int row_h,
              int search_top,int search_h,bool blink) {
        count=0;
        if(old_hover!=hover){
            for(int index=0;index<2;++index){
                const int item=index?hover:old_hover;
                if(item==-1)continue;
                // Footer, header, power actions and unknown rows require
                // a full rebuild. Only unfiltered app indices are linear.
                if(item<first || item-first>=rows)return false;
                int top=list_top+(item-first)*row_h;
                add(top,top+row_h);
            }
        }
        if(blink)add(search_top,search_top+search_h);
        return count>0;
    }
};
