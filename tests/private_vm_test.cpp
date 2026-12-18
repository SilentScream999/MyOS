#include <cassert>
#include <array>
#include <map>
#include <cstdio>
#include "../src/core/private_vm.h"

struct Memory {
    using Page=std::array<uint64_t,512>;
    std::map<uint64_t,Page> live;
    uint64_t next=0;
    int budget=10000;
    Memory(){assert(take()==4096);}
    uint64_t take(){
        if(!budget)return 0;
        --budget;
        next+=4096;
        live[next]={};
        return next;
    }
    uint64_t* table(uint64_t p){return live.at(p).data();}
    uint64_t* root(){return table(4096);}
    void drop(uint64_t p){assert(live.erase(p)==1);}
    void flush(uint64_t a){assert(a>=VM_BASE&&a<VM_BASE+VM_BYTES&&a%4096==0);}
    void checkpoint(){}
    uint64_t entry(uint64_t a){
        auto t=root();
        for(int shift=39;shift>=12;shift-=9){
            auto e=t[(a>>shift)&511];
            if(shift==12)return e;
            t=table(e&private_vm::mask);
        }
        return 0;
    }
    void release(){
        release_user_address_space(4096,[&](uint64_t p){return table(p);},[&](uint64_t p){drop(p);});
        assert(live.empty());
    }
};
int main(){
    using private_vm::control;
    Memory vm,other;
    for(unsigned n=0;n<private_vm::tables+2;++n){
        vm.budget=n;
        assert(control(vm,0,4096,3)==-12&&vm.live.size()==1&&vm.root()[2]==0);
    }
    vm.root()[2]=4096|7;
    assert(control(vm,0,4096,3)==-12&&vm.root()[2]==(4096|7));
    vm.root()[2]=0;
    for(auto op:{2,4,5,7,8,255})assert(control(vm,0,1,op)==-22);
    assert(control(vm,0,0,1)==-22&&control(vm,0,UINT64_MAX,1)==-22);
    assert(control(vm,UINT64_MAX-4095,4096,1)==-22);
    assert(control(vm,VM_BASE+VM_BYTES-4096,4097,1)==-22);
    vm.budget=private_vm::tables+2+513;
    assert(control(vm,0,514*4096,3)==-12);
    assert(vm.live.size()==private_vm::tables+3);
    for(unsigned i=0;i<514;++i)assert(!vm.entry(VM_BASE+4096*i));
    vm.budget=9000;
    auto a=control(vm,0,VM_BYTES,3);
    assert(a==VM_BASE&&control(vm,0,1,0)==-12);
    auto before=vm.entry(a);
    assert((before>>63)==1&&(before&7)==7);
    assert(control(vm,a,1,0)==0&&(vm.entry(a)&7)==1);
    assert(control(other,0,1,1)==a&&(other.entry(a)&7)==5);
    assert(control(vm,a,1,VM_QUERY)==0);
    assert(control(vm,a+4096,4096,VM_RELEASE)==0);
    assert(control(vm,a,8192,3)==-12&&(vm.entry(a)&7)==1);
    assert(control(vm,a,8192,VM_RELEASE)==-12&&vm.entry(a));
    assert(control(vm,0,1,1)==a+4096);
    assert(control(vm,a+4096,VM_BYTES-4096,VM_RELEASE)==0);
    vm.release();
    other.release();
    puts("PASS: VM bounds, collisions, protection, isolation, rollback and teardown");
}
