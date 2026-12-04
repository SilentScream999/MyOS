#include <cassert>
#include <atomic>
#include <thread>
#include <cstdio>
#include "src/core/cpu_local.h"
extern "C" { CpuLocal g_bsp_cpu; }
static uint64_t clock_now(){return cpu_info_snapshot(g_bsp_cpu).sampled_at;}
int main(){
    CpuLocal cpu{};cpu.index=3;cpu.info_flags=CPU_INFO_COMPOSITOR;
    uint64_t start=clock_now();cpu_idle_begin(cpu,start);
    auto first=cpu_info_snapshot(cpu);
    assert(first.index==3&&first.flags==CPU_INFO_COMPOSITOR);
    assert(first.idle_cycles==first.sampled_at-start);
    auto second=cpu_info_snapshot(cpu);
    assert(second.idle_cycles-first.idle_cycles==second.sampled_at-first.sampled_at);
    cpu_idle_end(cpu);uint64_t closed=cpu.idle_cycles;
    cpu_idle_end(cpu);assert(cpu.idle_cycles==closed);
    assert(cpu_info_snapshot(cpu).idle_cycles==closed);
    // Remote snapshots race real halt transitions, never seeing half an update.
    cpu=CpuLocal{};cpu.index=1;start=clock_now();
    std::atomic<bool> finished=false;
    std::thread writer([&]{
        for(unsigned i=0;i<20000;++i){
            cpu_idle_begin(cpu,clock_now());std::this_thread::yield();
            cpu_idle_end(cpu);
        }
        finished.store(true);
    });
    uint64_t previous=0;
    do{
        auto sample=cpu_info_snapshot(cpu);
        assert(sample.idle_cycles>=previous);
        assert(sample.idle_cycles<=sample.sampled_at-start);
        previous=sample.idle_cycles;
    }while(!finished.load());
    writer.join();
    CpuLocal siblings[4]{};
    for(unsigned i=0;i<4;++i){
        siblings[i].index=i;siblings[i].topology_known=true;
        siblings[i].topology_key=42+i%2;g_cpu_registry[i]=&siblings[i];
    }
    auto topology=cpu_topology_snapshot();
    assert(topology.complete&&topology.count==4&&topology.core_count==2);
    assert(topology.cpus[0].core==0&&topology.cpus[1].core==1);
    assert(topology.cpus[2].core==0&&topology.cpus[2].thread==1&&topology.cpus[2].siblings==5);
    assert(topology.cpus[3].siblings==10);
    siblings[3].topology_known=false;
    topology=cpu_topology_snapshot();
    assert(!topology.complete&&topology.core_count==0&&topology.cpus[3].core==UINT32_MAX);
    assert(topology.cpus[1].siblings==2); // unknown CPUs never become invented siblings
    for(auto& cpu:g_cpu_registry)cpu=nullptr;
    g_cpu_registry[0]=&g_bsp_cpu;
    puts("CPU snapshots: active halts, double wakeups and concurrent remote sampling passed");
    puts("CPU topology: interleaved SMT siblings, physical core counts and unknown topology passed");
}
