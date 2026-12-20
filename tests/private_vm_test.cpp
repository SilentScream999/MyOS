#include <cassert>
#include <array>
#include <map>
#include <cstdio>
#include "../src/core/ipc.h"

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
    ipc::Channel channel{};
    vm.budget=9000;
    IpcSurface s{(uint64_t)a,33,32};
    assert(channel.surface(vm,true,&s,false)==-12&&vm.entry(a));
    assert(!control(vm,a,4096,3));
    assert(channel.surface(vm,true,&s,false)==-12&&vm.entry(a));
    assert(control(vm,0,4096,3)==a+4096);
    auto frame=vm.entry(a)&private_vm::mask;
    auto tail=vm.entry(a+4096)&private_vm::mask;
    vm.live.at(tail).fill(~0ull);
    assert(!channel.surface(vm,true,&s,false));
    assert(!vm.entry(a)&&!vm.entry(a+4096));
    assert(vm.table(tail)[15]==~0ull&&!vm.table(tail)[16]);
    assert(channel.surface(vm,true,&s,false)==IPC_AGAIN);
    assert(control(vm,0,VM_BYTES,3)==a);
    assert(channel.surface(vm,false,&s,false)==-12&&channel.width==33);
    assert(!control(vm,a,VM_BYTES,VM_RELEASE));
    vm.budget=0;
    assert(!channel.surface(vm,false,&s,true));
    assert((vm.entry(s.address)&private_vm::mask)==frame&&(vm.entry(s.address)&7)==5);
    assert((vm.entry(s.address+4096)&private_vm::mask)==tail);
    assert(!channel.surface(vm,true,&s,false));
    channel.discard([&](uint64_t page){vm.drop(page);});
    assert(!vm.live.count(frame)&&!vm.live.count(tail));
    vm.budget=2000;
    constexpr unsigned fullBytes=1440*1024*4;
    IpcSurface full{(uint64_t)control(vm,0,fullBytes,3),1440,1024};
    assert(channel.surface(vm,true,&full,false)==IPC_INVALID);
    channel.webCoreWorker=true;
    full.height++;
    assert(channel.surface(vm,true,&full,false)==IPC_INVALID);
    full.height--;
    assert(!channel.surface(vm,true,&full,false));
    assert(!channel.surface(vm,false,&full,false));
    assert((vm.entry(full.address+fullBytes-4096)&7)==5);
    assert(!control(vm,full.address,fullBytes,VM_RELEASE));
    vm.budget=64;
    IpcResource resource{(uint64_t)control(vm,0,4200,3),4200,17};
    assert(!channel.resource(vm,false,&resource,false));
    assert(!vm.entry(resource.address));
    IpcResource second{(uint64_t)control(vm,0,4096,3),4096,19};
    assert(!channel.resource(vm,false,&second,false));
    IpcResource reply{(uint64_t)control(vm,0,4096,3),4096,17};
    assert(channel.resource(vm,false,&reply,false)==IPC_AGAIN);
    assert(!channel.resource(vm,true,&reply,false,true));
    assert(!channel.resource(vm,false,&reply,false,true));
    assert((vm.entry(reply.address)&7)==5);
    assert(!channel.resource(vm,true,&second,false));
    resource.bytes++;
    assert(channel.resource(vm,true,&resource,false)==IPC_INVALID);
    resource.bytes--;
    assert(!channel.resource(vm,true,&resource,false));
    assert((vm.entry(resource.address)&7)==5);
    assert(channel.resource(vm,true,&resource,false)==IPC_AGAIN);
    assert(!channel.resource(vm,false,&resource,false));
    channel.discard([&](uint64_t page){vm.drop(page);});
    assert(!channel.offers[0][1].bytes&&!channel.offers[0][0].bytes);
    vm.release();
    other.release();
    puts("PASS: VM bounds, collisions, protection, isolation, rollback, surface ownership and teardown");
}
