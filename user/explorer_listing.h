#ifndef WYZAR_EXPLORER_LISTING_H
#define WYZAR_EXPLORER_LISTING_H
// A bounded, globally ordered window. Every scan examines the whole source,
// keeping only the best Page entries beyond a cursor; no directory-size cap.
// A max heap makes admission O(log Page), independent of source size.
template<class Entry,unsigned Page> struct ExplorerPage {
    Entry items[Page]{},cursor{};unsigned count=0;
    uint64_t total=0,before=0,after=0;
    bool bounded=false,inclusive=false,reverse=false;
    int (*compare)(const Entry&,const Entry&)=nullptr;
    void begin(int (*order)(const Entry&,const Entry&),const Entry* boundary=nullptr,bool backwards=false,bool include=false){
        count=0;total=before=after=0;compare=order;bounded=boundary!=nullptr;reverse=backwards;inclusive=include;if(boundary)cursor=*boundary;
    }
    int order(const Entry& a,const Entry& b)const{return reverse?-compare(a,b):compare(a,b);}
    void sift(unsigned at){
        for(;;){unsigned child=at*2+1;if(child>=count)return;
            if(child+1<count&&order(items[child],items[child+1])<0)++child;
            if(order(items[at],items[child])>=0)return;auto value=items[at];items[at]=items[child];items[child]=value;at=child;}
    }
    void offer(const Entry& value){
        ++total;int relation=bounded?compare(value,cursor):1;
        if(bounded&&(reverse?(relation>0||(!inclusive&&!relation)):(relation<0||(!inclusive&&!relation)))){++before;return;}
        if(count<Page){unsigned at=count++;items[at]=value;
            while(at){unsigned parent=(at-1)/2;if(order(items[parent],items[at])>=0)break;auto old=items[parent];items[parent]=items[at];items[at]=old;at=parent;}}
        else {++after;if(order(value,items[0])<0){items[0]=value;sift(0);}}
    }
    void finish(){
        unsigned original=count;
        while(count>1){auto value=items[0];items[0]=items[count-1];items[count-1]=value;--count;sift(0);}count=original;
        if(reverse)for(unsigned i=0;i<count/2;++i){auto value=items[i];items[i]=items[count-i-1];items[count-i-1]=value;}
    }
};
#endif
