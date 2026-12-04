#include "src/core/process_info.h"
static uint64_t call(uint64_t nr,uint64_t a=0,uint64_t b=0,uint64_t c=0,uint64_t d=0,uint64_t e=0){
    register uint64_t r10 __asm__("r10")=d,r8 __asm__("r8")=e;uint64_t result;
    __asm__ volatile("syscall":"=a"(result):"a"(nr),"D"(a),"S"(b),"d"(c),"r"(r10),"r"(r8):"rcx","r11","memory");
    return result;
}
static CpuSnapshot before,after;
static CpuTopology topology;
static ProcessInfo rows[256];static ProcessPlacement placement;static ProcessTotals totals;
static bool check(){
    if(call(226,(uint64_t)&before)||!before.count||before.count>32)return false;
    if(call(227,(uint64_t)&topology)||topology.count!=before.count)return false;
    if((int64_t)call(227,0)!=-1||(int64_t)call(227,0xffff800000000000ull)!=-1)return false;
    if((int64_t)call(227,0x7fffffffffffULL)!=-1)return false;
    uint32_t cores=0;
    for(unsigned i=0;i<topology.count;++i){
        const auto& entry=topology.cpus[i];
        if(entry.index!=before.cpus[i].index)return false;
        if(entry.core==UINT32_MAX){if(topology.complete||entry.siblings)return false;continue;}
        if(entry.core>=32||!(entry.siblings&(1u<<entry.index)))return false;
        cores|=1u<<entry.core;unsigned thread=0;
        for(unsigned j=0;j<topology.count;++j){
            const auto& peer=topology.cpus[j];
            if(((entry.siblings>>peer.index)&1u)!=(entry.core==peer.core))return false;
            if(entry.core==peer.core){if(entry.siblings!=peer.siblings)return false;if(j<i)++thread;}
        }
        if(thread!=entry.thread)return false;
    }
    if(topology.complete){
        unsigned count=0;while(cores){count+=cores&1u;cores>>=1;}
        if(count!=topology.core_count)return false;
    }else if(topology.core_count)return false;
    if((int64_t)call(226,0)!=-1|| (int64_t)call(226,0xffff800000000000ull)!=-1)return false;
    if((int64_t)call(226,0x7fffffffffffULL)!=-1)return false;
    if((int64_t)call(218,(uint64_t)rows,256,(uint64_t)&totals,0,~0ull)<=0)return false; // legacy: ignore R8
    if((int64_t)call(218,(uint64_t)rows,256|PROCESS_INFO_WITH_PLACEMENT,(uint64_t)&totals,0,0)!=-1)return false;
    if((int64_t)call(218,(uint64_t)rows,256|PROCESS_INFO_WITH_PLACEMENT,(uint64_t)&totals,0,~0ull)!=-1)return false;
    int64_t count=(int64_t)call(218,(uint64_t)rows,256|PROCESS_INFO_WITH_PLACEMENT,(uint64_t)&totals,0,(uint64_t)&placement);
    if(count<1||count>256)return false;
    bool compositor=false;
    for(int i=0;i<count;++i){
        bool online=false;
        for(unsigned j=0;j<before.count;++j)if(before.cpus[j].index==placement.cpu[i]){
            online=true;
            if(rows[i].pid==1){compositor=true;if(!(before.cpus[j].flags&CPU_INFO_COMPOSITOR))return false;}
        }
        if(!online)return false;
    }
    if(!compositor)return false;
    call(35,150);
    if(call(226,(uint64_t)&after)||after.count!=before.count)return false;
    uint32_t seen=0;unsigned renderers=0;
    for(unsigned i=0;i<after.count;++i){
        auto& next=after.cpus[i];auto& old=before.cpus[i];
        if(next.index>=32||next.index!=old.index||(seen&(1u<<next.index)))return false;
        seen|=1u<<next.index;
        if(next.sampled_at<=old.sampled_at||next.idle_cycles<old.idle_cycles)return false;
        uint64_t elapsed=next.sampled_at-old.sampled_at,idle=next.idle_cycles-old.idle_cycles;
        if(idle>elapsed)return false;
        if(next.flags&CPU_INFO_COMPOSITOR)++renderers;
        // Unassigned APs should remain halted, and must still accrue idle time.
        if(next.index&&!(next.flags&CPU_INFO_COMPOSITOR)&&idle<elapsed*9/10)return false;
    }
    return renderers==1;
}
extern "C" void _start(){
    bool ok=check();const char* text=ok?"[cpu info] passed\n":"[cpu info] FAILED\n";
    unsigned n=0;while(text[n])++n;call(1,1,(uint64_t)text,n);call(60,ok?0:1);for(;;){}
}
