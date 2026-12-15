#ifndef WYZAR_IWL8265_DRIVER_H
#define WYZAR_IWL8265_DRIVER_H
#include "../net/iwl8265_probe.h"
#include "../net/iwl8265_boot.h"
#include "../net/iwl8265_nvm.h"
#include "../fs/runtime_report.h"
#include "pci_config.h"

namespace wifi {
namespace fw=net::iwl8265::fw;
namespace nv=fw::nvm;
extern "C" const uint8_t wyzar_iwl8265_firmware_start[],wyzar_iwl8265_firmware_end[];
static constexpr uint64_t mmio_base=0xffff8c0000100000ull;
static NetworkDevice selected{};static PciConfigAccess pci;
static bool found=false,ran=false;
static net::iwl8265::Result result;
static RuntimeReport<2048> report;
static bool report_attached=false;
static RecursiveSpinLock boot_lock;
static fw::Image firmware;
static fw::Error firmware_error=fw::missing;
static fw::BootResult firmware_result;
static nv::Summary nvm_summary;
static bool requested_nvm=false;
static bool pending=false,busy=false,attempted=false,sleeping=false;
static Task* service_thread=nullptr;
static uint64_t dma=0;
static void attach_report(vnode* point){report_attached=point&&report.attach(point);}
static void restore_report_mount(){if(report_attached&&!report.restore_mount())print((char*)"Wi-Fi: report mount unavailable");}
static void discover(uint64_t base,uint8_t first,const NetworkDevice& device){
    // Record only a known 8265 candidate; this never changes adapter selection.
    if(found||device.vendor_id!=0x8086||device.device_id!=0x24fd||device.subclass!=0x80)return;
    found=true;selected=device;pci={base,first,device.bus,device.slot,device.function};
}
struct Access {
    uint64_t cycles_per_us=3000;
    bool map(uint64_t physical){TtyIrqGuard guard;map_mmio_region(physical,mmio_base,4096);return true;}
    uint32_t read(unsigned reg){return *(volatile uint32_t*)(mmio_base+reg);}
    void write(unsigned reg,uint32_t value){*(volatile uint32_t*)(mmio_base+reg)=value;asm volatile("mfence":::"memory");}
    void delay_us(unsigned us){
        uint64_t start=_usb_rdtsc(),duration=cycles_per_us*us;
        for(unsigned budget=0;budget<1000000&&_usb_rdtsc()-start<duration;++budget)asm volatile("pause");
    }
};
struct BootAccess:Access {
    bool map(uint64_t physical){TtyIrqGuard guard;map_mmio_region(physical,mmio_base,8192);return true;}
    uint64_t now_us(){return _usb_rdtsc()/cycles_per_us;}
    void publish(){asm volatile("mfence":::"memory");}
    void acquire(){asm volatile("lfence":::"memory");}
};
__attribute__((noinline)) static void publish_report(){
    fw::BootResult boot;nv::Summary nvm;bool with_nvm;
    {IrqSpinGuard guard(boot_lock);boot=firmware_result;nvm=nvm_summary;with_nvm=requested_nvm;}
    char text[2048]{};unsigned length=0;
    auto append=[&](const char* value){while(*value&&length+1<sizeof(text))text[length++]=*value++;text[length]=0;};
    auto hex=[&](uint32_t value,unsigned digits){const char* alphabet="0123456789abcdef";
        for(unsigned i=digits;i;--i){char part[2]={alphabet[(value>>((i-1)*4))&15],0};append(part);}};
    append("Wyzar Wi-Fi bring-up v1\nBoot snapshot; not live after radio changes or Sleep/wake.\n");
    if(!found)append("Controller: no Intel 8265 PCI candidate found.\n");
    else{
        append("Controller: Intel Dual Band Wireless-AC 8265\nPCI\\VEN_");hex(selected.vendor_id,4);append("&DEV_");hex(selected.device_id,4);
        append("&SUBSYS_");hex(((uint32_t)selected.subsystem_device<<16)|selected.subsystem_vendor,8);append("&REV_");hex(selected.revision,2);
        append("\nProbe: ");append(result.complete&&result.restored?"passed":result.matched?"failed":"unsupported identity");
        append("\nError: ");append(net::iwl8265::error_text(result.error));
        append("\nHost/PCI state restored: ");append(!result.changed?"not needed (no hardware changes)":result.restored?"yes":"not confirmed");
        if(result.csr_read){
            append("\nCSR HW revision: ");hex(result.revision,8);append("\nCSR HW interface: ");hex(result.interface,8);
            append("\nCSR GP control: ");hex(result.control,8);append("\nCSR reset: ");hex(result.reset_state,8);
        }else append("\nCSR registers: not read");
        append("\nRadio switch at probe: ");append(result.complete?(result.control&net::iwl8265::radio_enabled?"enabled":"blocked"):"unknown");
        append("\nRequired firmware: iwlwifi-8265-36.ucode\nFirmware container: ");
        append(firmware_error==fw::valid?"validated (36.ca7b901d.0)":"not validated");
        append("\nFirmware test: ");
        append(with_nvm&&boot.alive?"passed (INIT ALIVE)":boot.stage==fw::idle?"not requested; use net wifi firmware or net wifi nvm":boot.stage==fw::queued?"queued":
            boot.stage==fw::passed?"passed (INIT ALIVE)":boot.stage==fw::failed?"failed":"running");
        if(boot.stage!=fw::idle&&boot.stage!=fw::queued){
            append(with_nvm?"\nCheckpoint error: ":"\nFirmware error: ");append(fw::boot_error_text(boot.error));
            append("\nFirmware stage/section/chunks (hex): ");hex(boot.last_stage,2);append("/");hex(boot.section,2);append("/");hex(boot.chunks,4);
            append("\nFirmware bytes loaded (hex): ");hex(boot.loaded,8);
            append("\nFirmware ALIVE: ");append(boot.alive?"yes":"no");
            append("\nFirmware DMA disabled: ");append(boot.dma_disabled?"yes":"not confirmed");
            append("\nFirmware interrupt/FH status: ");hex(boot.interrupt,8);append("/");hex(boot.fh_interrupt,8);
            if(boot.alive){append("\nALIVE LMAC/UMAC major (hex): ");hex(boot.notification.lmac_major,8);append("/");hex(boot.notification.umac_major,8);}
            if(with_nvm){
                append("\nNVM test: ");append(boot.stage==fw::passed&&nvm.configuration_valid?"passed":boot.stage==fw::failed?"failed":"running");
                append("\nPaging configured: ");append(nvm.paging_ready?"yes":"no");
                append("\nNVM section/offset/status (hex): ");hex(nvm.last_section,2);append("/");hex(nvm.last_offset,4);append("/");hex(nvm.last_status,4);
                append("\nNVM sections/bytes/commands (hex): ");hex(nvm.sections,2);append("/");hex(nvm.bytes,8);append("/");hex(nvm.commands,4);
                if(nvm.optional_status){append("\nAddress override unavailable; firmware status (hex): ");hex(nvm.optional_status,4);}
                if(nvm.reply_error){
                    append("\nNVM reply error: ");append(nv::reply_error_text(nvm.reply_error));
                    append("\nNVM reply bytes/data/section/offset (hex): ");hex(nvm.reply_bytes,4);append("/");hex(nvm.data_bytes,4);
                    append("/");hex(nvm.reply_section,4);append("/");hex(nvm.reply_offset,4);
                }
                if(nvm.configuration_valid){
                    append("\nNVM version: ");hex(nvm.version,8);
                    append("\nBands: ");append(nvm.band24?"2.4 GHz ":"");append(nvm.band5?"5 GHz":"");
                    append("\nTX/RX antenna masks: ");hex(nvm.tx_antennas,1);append("/");hex(nvm.rx_antennas,1);
                    append("\nNVM records marked valid (hex): ");hex(nvm.valid_records,2);
                    append("\nLocation-aware regulatory flag: ");append(nvm.lar?"enabled":"disabled");
                    append("\nFactory address valid: yes (value omitted)");
                    append("\nAddress source: ");append(nvm.address_from_factory?"factory registers":"NVM override");
                }
            }
        }
        append("\n");
    }
    if(boot.stage==fw::idle)append("No firmware or DMA queues started. ");
    else if(boot.stage==fw::passed||boot.stage==fw::failed)append("One firmware attempt per boot; published DMA pages retained until reboot. ");
    append("Scanning/joining is not implemented yet.\n");
    bool published=true;
    {IrqSpinGuard guard(boot_lock);
        // A preempted queued/running render must not replace a newer result.
        if(boot.stage!=firmware_result.stage)return;
        if(report_attached)published=report.publish(text,length);
    }
    if(!published)print((char*)"Wi-Fi: report publication failed");
}
static void boot_probe(){
    if(ran)return;ran=true;
    Access access;access.cycles_per_us=_usb_tsc_hz()/1000000;if(!access.cycles_per_us)access.cycles_per_us=3000;
    if(found)result=net::iwl8265::probe(selected,pci,access);
    if(result.complete&&result.restored)firmware_error=fw::parse(wyzar_iwl8265_firmware_start,
        (uint64_t)wyzar_iwl8265_firmware_end-(uint64_t)wyzar_iwl8265_firmware_start,firmware);
    publish_report();
    print((char*)(!found?"Wi-Fi: no Intel 8265 candidate":result.complete&&result.restored?
        "Wi-Fi: Intel 8265 wake/access probe passed; firmware stage pending":"Wi-Fi: Intel 8265 probe incomplete; see /run/wifi.txt"));
}
static bool begin_sleep(){IrqSpinGuard guard(boot_lock);
    if(busy||pending||(firmware_result.dma_exposed&&!firmware_result.dma_disabled))return false;sleeping=true;return true;}
static void end_sleep(){IrqSpinGuard guard(boot_lock);sleeping=false;}
__attribute__((noinline)) static int64_t request_firmware(bool with_nvm=false){
    {IrqSpinGuard guard(boot_lock);
        if(!found||!result.complete||!result.restored)return -3;
        if(firmware_error!=fw::valid)return -5;
        if(busy||pending||attempted||sleeping)return -2;
        requested_nvm=with_nvm;nvm_summary={};attempted=pending=busy=true;firmware_result={};firmware_result.stage=fw::queued;
        if(service_thread&&service_thread->state==TaskState::BLOCKED){service_thread->wake_at_tick=0;service_thread->state=TaskState::READY;}
    }
    publish_report();return 0;
}
static void service(){
    {IrqSpinGuard guard(boot_lock);service_thread=g_current_task;}asm volatile("sti":::"memory");
    for(;;){bool work=false;
        {IrqSpinGuard guard(boot_lock);work=pending;pending=false;
            if(!work){service_thread->wake_at_tick=0;service_thread->state=TaskState::BLOCKED;}}
        if(!work){TtyIrqGuard guard;while(service_thread->state==TaskState::BLOCKED){schedule();if(service_thread->state==TaskState::BLOCKED)scheduler_idle_halt();}continue;}
        {IrqSpinGuard guard(boot_lock);firmware_result.stage=fw::preparing;}publish_report();
        BootAccess access;access.cycles_per_us=_usb_tsc_hz()/1000000;if(!access.cycles_per_us)access.cycles_per_us=3000;
        bool with_nvm;{IrqSpinGuard guard(boot_lock);with_nvm=requested_nvm;}
        unsigned bytes=with_nvm?nv::allocation_bytes(firmware):fw::dma_bytes;
        unsigned pages=bytes/4096;dma=pages?alloc_phys_pages(pages):0;
        uint8_t* memory=dma?(uint8_t*)(HHDM+dma):nullptr;
        fw::BootResult next;nv::Summary summary{};
        if(with_nvm){nv::Readout<PciConfigAccess,BootAccess> boot(pci,access,selected,firmware,memory,dma,bytes);
            next=boot.run();summary=boot.summary;}
        else{fw::Bootstrap<PciConfigAccess,BootAccess> boot(pci,access,selected,firmware,memory,dma);next=boot.run();}
        if(dma&&!next.dma_exposed){free_phys_pages(dma,pages);dma=0;}
        {IrqSpinGuard guard(boot_lock);firmware_result=next;nvm_summary=summary;busy=false;}
        publish_report();print((char*)(next.stage==fw::passed?(with_nvm?"Wi-Fi: NVM checkpoint passed; DMA stopped":"Wi-Fi: INIT firmware ALIVE; DMA stopped"):
            "Wi-Fi: checkpoint failed; see /run/wifi.txt"));
    }
}
}
#endif
