#ifndef WYZAR_NETWORK_IRQ_TEST_BACKEND_H
#define WYZAR_NETWORK_IRQ_TEST_BACKEND_H
// Included only in a private QEMU test kernel. Never packaged in normal images.
namespace network_irq_test {
static PciConfigAccess config;static pci_msi::Route route;
static uint64_t mmio=0;static unsigned cap=0;static Task* thread=nullptr;static bool waiting=false;
extern "C" {volatile uint32_t network_irq_test_result=0,network_irq_test_count=0,network_irq_test_wakes=0;}
static uint32_t read(unsigned reg){return *(volatile uint32_t*)(mmio+reg);}
static void write(unsigned reg,uint32_t value){*(volatile uint32_t*)(mmio+reg)=value;}
static void interrupt(){
    uint32_t status=read(0x24);if(!status)return;write(0x64,status);(void)read(0x24);
    network_irq_test_count=network_irq_test_count+1;
    if(waiting&&thread&&thread->state==TaskState::BLOCKED){thread->wake_at_tick=0;thread->state=TaskState::READY;network_irq_test_wakes=network_irq_test_wakes+1;}
}
static void discover(uint64_t base,uint8_t first,uint8_t bus,uint8_t slot,uint8_t function,uint32_t id){
    if(id!=0x11e81234||mmio)return;config={base,first,bus,slot,function};
    uint32_t bar=config.r32(0x10);if(!bar||(bar&1))return;
    uint64_t physical=bar&~15u;if((bar&6)==4)physical|=(uint64_t)config.r32(0x14)<<32;
    mmio=0xffff8e0000000000ull;map_mmio_region(physical,mmio,4096);
    config.w16(4,config.r16(4)|0x406u);cap=pci_msi::find(config);
}
static void run(){
    thread=g_current_task;asm volatile("sti":::"memory");
    if(!mmio||!cap){network_irq_test_result=1;return;}
    unsigned vector;
    {TtyIrqGuard guard;vector=device_irq::allocate(interrupt);
        if(!vector||!route.enable(config,cap,device_irq::destination,vector)){network_irq_test_result=2;return;}}
    for(unsigned i=0;i<64;++i){TtyIrqGuard guard;unsigned expected=network_irq_test_count+1;
        waiting=true;thread->state=TaskState::BLOCKED;thread->wake_at_tick=g_tick_count+500;write(0x60,1u<<(i&7));
        while(thread->state==TaskState::BLOCKED){schedule();if(thread->state==TaskState::BLOCKED)scheduler_idle_halt();}
        waiting=false;if(network_irq_test_count!=expected||read(0x24)){network_irq_test_result=3;return;}
    }
    {TtyIrqGuard guard;route.disable(config);}
    for(unsigned i=0;i<1000&&(!ethernet::profile_loaded||ethernet::services.dhcp_state!=4);++i)task_sleep_ms(10);
    if(!ethernet::ready||ethernet::services.dhcp_state!=4){network_irq_test_result=4;return;}
    uint64_t dma=ethernet::dma,recovered=ethernet::recovery.successes;
    {ethernet::SleepNetwork parked;if(!parked.park()||!ethernet::recovery.suspended||ethernet::link){network_irq_test_result=5;return;}}
    for(unsigned i=0;i<1000&&(ethernet::recovery.successes==recovered||ethernet::services.dhcp_state!=4);++i)task_sleep_ms(10);
    if(ethernet::recovery.successes!=recovered+1||ethernet::recovery.failures||ethernet::recovery.suspended||
       ethernet::services.dhcp_state!=4||!ethernet::link||ethernet::dma!=dma){network_irq_test_result=6;return;}
    network_irq_test_result=0x600d;
}
}
#endif
