#include <cassert>
#include <cstdio>
static void consume();
#define GPU_POLL_HOOK() consume()
#define GPU_TIMEOUT_TSC 30000000ULL
#include "src/drivers/gpu_vcs_test.h"

static uint32_t regs[64],commands[8192],completion;
static unsigned scenario;
static void consume(){
    auto& head=regs[0x34/4];
    unsigned tail=regs[0x30/4];
    if(head==tail || scenario==1 || (scenario==2 && head))return;
    assert(tail==head+16 && tail<=32);
    auto* packet=commands+head/4;
    assert(packet[0]==(head?0x13004002u:0x13044002u));
    assert(packet[1]==0x20008004 && packet[2]==0);
    assert(packet[3]==(head?0x56435332u:0x56435331u));
    completion=packet[3]+(scenario==3);
    head=tail;
}
int main(){
    const unsigned expected[]={0,6,9,7};
    for(scenario=0;scenario<4;++scenario){
        GpuRing r{};
        r.regs=regs;r.cpu=commands;r.size=sizeof(commands);
        r.fence_cpu=&completion;r.fence_gfx=0x20008000;
        completion=0x56435332;
        assert(gpu_vcs_test(r,0x20000000)==expected[scenario]);
        if(!scenario)assert(completion==0x56435332 && regs[0x34/4]==32);
    }
    puts("PASS VCS command encoding, two completions, stale memory, first/second timeout and wrong marker");
}
