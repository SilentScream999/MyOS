#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
#define WYZAR_CPU_LOCAL_H
#define KERNEL_GATE_HOST_TEST
struct CpuLocal {uint32_t index=0;bool kernel_waiting=false;};
static thread_local CpuLocal local;
static CpuLocal& cpu_local(){return local;}
#include "src/core/kernel_gate.h"
static std::atomic<uint64_t> polls{0};
static void poll(){polls.fetch_add(1,std::memory_order_relaxed);}
int main(){
    g_kernel_wait_poll=poll;kernel_gate_enable(1);kernel_gate_leave();
    g_kernel_gate.next=g_kernel_gate.serving=0xfffffff0u; // exercise ticket wrap
    uint64_t count=0;std::vector<std::thread> workers;
    for(unsigned cpu=0;cpu<8;++cpu)workers.emplace_back([&,cpu]{
        local.index=cpu;
        for(unsigned i=0;i<4000;++i){
            kernel_gate_enter();
            assert(g_kernel_gate.owner==cpu+1);
            kernel_gate_enter(); // entry while already in this CPU's kernel
            ++count;
            if((i&127)==0)std::this_thread::yield();
            kernel_gate_leave();
        }
    });
    for(auto& worker:workers)worker.join();
    assert(count==32000&&g_kernel_gate.owner==0);
    assert(g_kernel_gate.next==g_kernel_gate.serving&&polls.load()>0);
    assert(g_kernel_stall_serial>128);
    for(const auto& event:g_kernel_stalls){
        assert(event.serial&&g_kernel_stall_serial-event.serial<128&&event.end>=event.begin);
        assert(event.kind==STALL_GATE_WAIT||event.kind==STALL_GATE_HOLD);
    }
    unsigned static boundaries=0;
    static uint64_t previous=0;
    g_gate_observer=[](bool wait,unsigned cpu,uint64_t a,uint64_t b) {
        assert(!cpu && a<=b && g_kernel_gate.owner==1);
        if (!boundaries) assert(wait);
        else assert(!wait && a==previous);
        ++boundaries;previous=b;
    };
    kernel_gate_enter();
    kernel_gate_enter(); // nested entry leaves the active slice intact
    kernel_gate_switch();
    kernel_gate_switch();
    kernel_gate_leave();
    assert(boundaries==4);
    g_gate_observer=nullptr;
    g_kernel_stall_threshold=1;
    uint64_t before=g_kernel_stall_serial;
    kernel_gate_enter();for(unsigned i=0;i<1000;++i)__asm__ volatile("pause");kernel_gate_release(0x1234);
    assert(g_kernel_stall_serial>before);
    const auto& event=g_kernel_stalls[g_kernel_stall_serial%128];
    assert(event.serial==g_kernel_stall_serial&&event.kind==STALL_GATE_HOLD&&event.end>event.begin);
    assert(event.interrupted_rip==0x1234);
    puts("Kernel gate: 8 CPUs, FIFO handoffs, nested entry and masked-wait polling passed.");
}
