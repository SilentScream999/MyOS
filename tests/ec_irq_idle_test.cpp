#include <cassert>
#include <cstdint>
#include "src/drivers/thinkpad_ec_protocol.h"
#include "src/drivers/power_diagnostics.h"

static constexpr uint16_t PIC2_DATA=0xa1;
static uint8_t masks[65536];
static unsigned reads,writes,registrations;
static uint64_t ec_irq_rearms,ec_irq_idle_skips;
static bool ec_irq_reported;
static ThinkpadEcDelivery ec_delivery;
struct TtyIrqGuard {};
static uint8_t inb(uint16_t port){++reads;return masks[port];}
static void outb(uint16_t port,uint8_t value){++writes;masks[port]=value;}
static void ec_sci_interrupt(){}
static void print(char*){}
static void irq_register(unsigned irq,void(*handler)()){
    assert(irq==9&&handler==ec_sci_interrupt);
    ++registrations;outb(PIC2_DATA,inb(PIC2_DATA)&~2u);
}
// Compile the production routine, so a repeated irq_register on the idle
// path fails this regression rather than merely testing a parallel model.
#include "../.storage-test/ec_irq_idle_under_test.h"

int main(){
    finish_ec_events(true);
    assert(!reads&&!writes&&!registrations); // Never touch an unowned SCI.
    ec_delivery.installed=true;masks[PIC2_DATA]=0xfe;masks[0x4d1]=0x80;
    finish_ec_events(true);
    assert(registrations==1&&ec_irq_rearms==1&&masks[PIC2_DATA]==0xfc);
    assert(masks[0x4d1]==0x82); // Preserve unrelated IRQ routing and mask bits.
    unsigned idle_writes=writes,idle_reads=reads;
    for(unsigned i=0;i<1250;++i)finish_ec_events(true);
    assert(writes==idle_writes&&registrations==1);
    assert(reads-idle_reads==1250&&ec_irq_idle_skips==1250);

    ThinkpadEcEvents events;
    masks[PIC2_DATA]|=2;ec_delivery.interrupt(events,0x20);
    finish_ec_events(true);
    assert(registrations==2&&!ec_delivery.pending&&events.pending);
    assert(!(masks[PIC2_DATA]&2)); // Rearm real interrupts; retain query latch.
    ec_delivery.pause();finish_ec_events(true);
    assert(masks[PIC2_DATA]&2);
    for(unsigned i=0;i<10;++i)finish_ec_events(true);
    assert(registrations==2); // Worker cannot undo suspend masking.
    ec_delivery.resume();finish_ec_events(true);
    assert(registrations==3&&!(masks[PIC2_DATA]&2));
    finish_ec_events(false);
    assert(masks[PIC2_DATA]&2);
    finish_ec_events(false);assert(registrations==3);
    finish_ec_events(true);assert(registrations==4);
    masks[PIC2_DATA]|=2;finish_ec_events(true);
    assert(registrations==5); // Recover an external mask without stale cache.
}
