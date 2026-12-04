#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>
#include "src/core/cpu_mailbox.h"
#include "src/gui/parallel_alpha.h"

int main(){
    CpuMailbox mailbox;
    std::atomic<bool> stop=false;
    std::thread worker([&](){while(!stop.load(std::memory_order_relaxed)){
        if(!mailbox.run())std::this_thread::yield();
    }});
    auto start=[&](void (*fn)(void*),void* arg)->CpuMailbox*{
        return mailbox.submit(fn,arg)?&mailbox:nullptr;
    };
    auto join=[](CpuMailbox* job){while(!job->done())std::this_thread::yield();job->finish();};
    assert(!mailbox.submit(nullptr,nullptr));
    // Exercise argument publication, output visibility and rejection of an
    // occupied slot across thousands of actual concurrent handoffs.
    struct Data {uint64_t input,output;};
    for(uint64_t i=0;i<10000;++i){
        Data data{i,0};
        assert(start([](void* p){auto& d=*(Data*)p;d.output=d.input*17+9;},&data));
        assert(!mailbox.submit([](void*){},nullptr));
        while(!mailbox.done())std::this_thread::yield();
        assert(data.output==i*17+9);
        mailbox.finish();
    }
    constexpr int w=401,h=281,stride=w+9,sw=321,sh=219,sp=sw+7;
    std::vector<uint32_t> source(sp*sh),actual(stride*h+16),expected;
    uint32_t random=234;
    auto next=[&](){random=random*1664525u+1013904223u;return random;};
    for(unsigned pass=0;pass<80;++pass){
        for(auto& p:source)p=next();
        for(auto& p:actual)p=next();expected=actual;
        VisibleRect client{-(int)(next()%30),-(int)(next()%20),w+(int)(next()%30),h+(int)(next()%20)};
        VisibleRect clip{(int)(next()%7),(int)(next()%9),w-(int)(next()%8),h-(int)(next()%10)};
        AlphaSurface input{source.data(),sw,sh,sp*4};
        uint64_t serial=alpha_render({expected.data(),w,h,stride*4},input,client,clip);
        uint64_t parallel=alpha_render_parallel({actual.data(),w,h,stride*4},input,client,clip,start,join);
        assert(serial==parallel);assert(actual==expected);
    }
    // Small clips and aliasing must never submit a job; unavailable workers
    // must preserve the serial path, including malformed and empty inputs.
    auto reject=[](void (*)(void*),void*)->CpuMailbox*{assert(false);return nullptr;};
    AlphaTarget target{actual.data(),w,h,stride*4};
    AlphaSurface input{source.data(),sw,sh,sp*4};
    alpha_render_parallel(target,input,{0,0,w,h},{0,0,8,8},reject,join);
    alpha_render_parallel(target,{actual.data(),w,h,stride*4},{0,0,w,h},{0,0,w,h},reject,join);
    assert(alpha_render_parallel(target,input,{0,0,w,h},{0,0,0,0},reject,join)==0);
    auto unavailable=[](void (*)(void*),void*)->CpuMailbox*{return nullptr;};
    expected=actual;
    assert(alpha_render_parallel(target,input,{0,0,w,h},{0,0,w,h},unavailable,join)==
           alpha_render({expected.data(),w,h,stride*4},input,{0,0,w,h},{0,0,w,h}));
    assert(actual==expected);
    assert(mailbox.completed==10080);
    stop.store(true,std::memory_order_relaxed);worker.join();
    puts("CPU mailbox: 10,000 concurrent handoffs, busy rejection, parallel compositor pixels/padding, alias and serial fallbacks passed.");
}
