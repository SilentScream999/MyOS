#pragma once
namespace rich {
// Offsets refer to the retained document part. History stores compact IDs
// so a text edit and its formatting are restored together.
struct Run {
    fmt::Style style;
    unsigned start,bytes,paragraph;
    uint16_t changed;
    bool operator==(const Run&)const=default;
};
struct Pool {
    Run runs[4096];
    unsigned count;
    void reset(){count=1;runs[0]={};}
    int add(const Run& run){
        if(!count)reset();
        for(unsigned i=count;i>0;--i)if(runs[i-1]==run)return i-1;
        if(count==4096)return -1;
        runs[count]=run;return count++;
    }
};
static Pool pools[2];
static Pool *pool=pools,*next=pools+1;
static uint16_t ids[CAP+1],temp[CAP+1];
static unsigned pending=CAP+1;
static uint16_t pen;
static uint16_t at(unsigned i){
    return pending==i?pen:ids[i&&(!text[i]||text[i]=='\n')&&text[i-1]!='\n'?i-1:i];
}
static void shift(unsigned first,unsigned last,unsigned n){
    auto id=first==last&&pending==first?pen:ids[first==last&&first&&text[first-1]!='\n'?first-1:first];
    pending=CAP+1;
    if(first+n>last){
        for(unsigned i=length+1;i>last;--i)ids[i-1-last+first+n]=ids[i-1];
    }else for(unsigned i=last;i<=length;++i)ids[first+n+i-last]=ids[i];
    for(unsigned j=0;j<n;++j)ids[first+j]=id;
}
}
