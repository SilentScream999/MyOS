#ifndef WYZAR_IWL8265_DRIVER_H
#define WYZAR_IWL8265_DRIVER_H
#include "../net/iwl8265_probe.h"
#include "../net/iwl8265_boot.h"
#include "../net/iwl8265_nvm.h"
#include "../net/iwl8265_runtime.h"
#include "../net/iwl8265_scan.h"
#include "../net/wifi_scan_cache.h"
#include "../fs/runtime_report.h"
#include "pci_config.h"

namespace wifi {
namespace fw=net::iwl8265::fw;
namespace nv=fw::nvm;
namespace rt=fw::runtime;
namespace sc=fw::scan;
extern "C" const uint8_t wyzar_iwl8265_firmware_start[],wyzar_iwl8265_firmware_end[];
static constexpr uint64_t mmio_base=0xffff8c0000100000ull;
static NetworkDevice selected{};static PciConfigAccess pci;
static bool found=false,ran=false;
static net::iwl8265::Result result;
static RuntimeReport<3072> report;
static bool report_attached=false;
static RecursiveSpinLock boot_lock;
static fw::Image firmware;
static fw::Image operational;
static rt::Metadata runtime_metadata;
static bool runtime_valid=false;
static fw::Error firmware_error=fw::missing;
static fw::BootResult firmware_result;
static nv::Summary nvm_summary;
static rt::Summary runtime_summary;
static sc::Summary scan_summary;
static net::wifi::ScanCache scan_cache;
static bool requested_nvm=false,requested_runtime=false,requested_scan=false;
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
    fw::BootResult boot;nv::Summary nvm;rt::Summary runtime;sc::Summary scan;bool with_nvm,with_runtime,with_scan;
    {IrqSpinGuard guard(boot_lock);boot=firmware_result;nvm=nvm_summary;runtime=runtime_summary;scan=scan_summary;with_nvm=requested_nvm;with_runtime=requested_runtime;with_scan=requested_scan;}
    char text[3072]{};unsigned length=0;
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
        append((with_runtime?runtime.init_alive:with_nvm&&boot.alive)?"passed (INIT ALIVE)":boot.stage==fw::idle?"not requested; use net wifi firmware, nvm or runtime CA":boot.stage==fw::queued?"queued":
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
                append("\nNVM test: ");append(nvm.configuration_valid?"passed":boot.stage==fw::failed?"failed":"running");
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
            if(with_runtime){
                append("\nRuntime checkpoint: ");append(runtime.regulatory_ready&&runtime.replayed&&boot.dma_disabled?"passed":boot.stage==fw::failed?"failed":"running");
                append("\nRuntime phase: ");append(runtime.phase?"operational firmware":"INIT calibration");
                append("\nRuntime last command (hex): ");hex(runtime.last_command,2);
                append("\nINIT calibration: ");append(runtime.calibrated?"passed":"not completed");
                append("\nCalibration records/bytes (hex): ");hex(runtime.records,2);append("/");hex(runtime.bytes,8);
                if(boot.error==fw::calibration_invalid){append("\nCalibration type/size/group (hex): ");hex(runtime.last_db_type,4);append("/");hex(runtime.last_db_size,4);append("/");hex(runtime.last_db_group,4);}
                append("\nOperational ALIVE: ");append(runtime.operational_alive?"yes":"no");
                append("\nOperational paging: ");append(runtime.operational_paging?"yes":"no");
                append("\nCalibration replay: ");append(runtime.replayed?"passed":"not completed");
                append("\nReplay/total commands (hex): ");hex(runtime.replay_commands,4);append("/");hex(runtime.commands,4);
                append("\nHost country: CA (restricted initial channel subset)");
                append("\nRegulatory discovery: ");append(runtime.regulatory_ready?"passed":"not completed");
                append("\nRegulatory status/count/bytes/domain (hex): ");hex(runtime.regulatory_status,8);append("/");hex(runtime.regulatory_channels,4);append("/");hex(runtime.regulatory_bytes,4);append("/");hex(runtime.firmware_country,4);
                if(runtime.regulatory_ready){
                    char country[3]={(char)(runtime.firmware_country>>8),(char)runtime.firmware_country,0};
                    append("\nFirmware domain: ");append(runtime.firmware_country?country:"00");
                    append("\nPassive/active candidate channels (hex): ");hex(runtime.scannable,2);append("/");hex(runtime.active,2);
                }
                if(!with_scan)append("\nNo scan, association or network-data command was sent.");
            }
            if(with_scan){
                append("\nPassive scan: ");append(boot.stage==fw::passed&&scan.complete?"passed":boot.stage==fw::failed?"failed":"running");
                append("\nScan setup/auxiliary: ");append(scan.configured?"ready":"incomplete");append("/");append(scan.auxiliary?"ready":"incomplete");
                append("\nScan command/status/channels (hex): ");hex(scan.last_command,2);append("/");hex(scan.status,2);append("/");hex(scan.channels,2);
                append("\nAux station API/bytes/status (hex): ");hex(scan.station_version,2);append("/");hex(scan.station_bytes,2);append("/");hex(scan.station_status,8);
                append("\nRX frames/beacons/CRC drops/malformed (hex): ");hex(scan.frames,8);append("/");hex(scan.beacons,8);append("/");hex(scan.crc_dropped,8);append("/");hex(scan.malformed,8);
                append("\nNetworks/WPA2-CCMP/MCC hints (hex): ");hex(scan.networks,2);append("/");hex(scan.supported,2);append("/");hex(scan.mcc_updates,4);
                append("\nNetwork names and addresses omitted; results belong to the requesting process.");
                append("\nPassive requests only; no association or network-data command was sent.");
            }
        }
        append("\n");
    }
    if(boot.stage==fw::idle)append("No firmware or DMA queues started. ");
    else if(boot.stage==fw::passed||boot.stage==fw::failed)append("One firmware attempt per boot; published DMA pages retained until reboot. ");
    append("Use net wifi scan CA for passive discovery; joining is not implemented yet.\n");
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
    if(result.complete&&result.restored){
        uint64_t size=(uint64_t)wyzar_iwl8265_firmware_end-(uint64_t)wyzar_iwl8265_firmware_start;
        firmware_error=fw::parse(wyzar_iwl8265_firmware_start,size,firmware);
        runtime_valid=firmware_error==fw::valid&&rt::parse(wyzar_iwl8265_firmware_start,size,operational,runtime_metadata);
    }
    publish_report();
    print((char*)(!found?"Wi-Fi: no Intel 8265 candidate":result.complete&&result.restored?
        "Wi-Fi: Intel 8265 wake/access probe passed; firmware stage pending":"Wi-Fi: Intel 8265 probe incomplete; see /run/wifi.txt"));
}
static bool begin_sleep(){IrqSpinGuard guard(boot_lock);
    if(busy||pending||(firmware_result.dma_exposed&&!firmware_result.dma_disabled))return false;
    scan_cache.release();sleeping=true;return true;}
static void end_sleep(){IrqSpinGuard guard(boot_lock);sleeping=false;}
static bool scan_owner_alive(){
    Task* task=g_task_list;if(task)do{if(task->pid==scan_cache.owner&&task->state!=TaskState::DEAD)return true;task=task->next;}while(task&&task!=g_task_list);return false;
}
static int64_t scan_results(uint32_t pid,NetworkWifiScanQuery& query){
    IrqSpinGuard guard(boot_lock);
    if(scan_cache.owner&&!busy&&!scan_owner_alive())scan_cache.release();
    return scan_cache.query(pid,query);
}
__attribute__((noinline)) static int64_t request_firmware(bool with_nvm=false,bool with_runtime=false,bool with_scan=false,uint32_t owner=0){
    with_runtime|=with_scan;with_nvm|=with_runtime;
    {IrqSpinGuard guard(boot_lock);
        if(!found||!result.complete||!result.restored)return -3;
        if(firmware_error!=fw::valid||(with_runtime&&!runtime_valid))return -5;
        if(with_scan&&(!owner||runtime_metadata.scan_version!=7||runtime_metadata.scan_config_version!=2||runtime_metadata.scan_channels<15||runtime_metadata.scan_channels>64))return -5;
        if(busy||pending||attempted||sleeping)return -2;
        requested_nvm=with_nvm;requested_runtime=with_runtime;requested_scan=with_scan;nvm_summary={};runtime_summary={};scan_summary={};
        if(with_scan)scan_cache.begin(owner);else scan_cache.release();
        attempted=pending=busy=true;firmware_result={};firmware_result.stage=fw::queued;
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
        bool with_nvm,with_runtime,with_scan;{IrqSpinGuard guard(boot_lock);with_nvm=requested_nvm;with_runtime=requested_runtime;with_scan=requested_scan;}
        unsigned bytes=with_runtime?rt::allocation_bytes(firmware,operational):with_nvm?nv::allocation_bytes(firmware):fw::dma_bytes;
        unsigned pages=bytes/4096;dma=pages?alloc_phys_pages(pages):0;
        uint8_t* memory=dma?(uint8_t*)(HHDM+dma):nullptr;
        fw::BootResult next;nv::Summary summary{};rt::Summary runtime{};sc::Summary scanned{};
        if(with_runtime){const char country[2]={'C','A'};
            rt::Checkpoint<PciConfigAccess,BootAccess> boot(pci,access,selected,firmware,operational,runtime_metadata,memory,dma,bytes,country);
            sc::Collector<PciConfigAccess,BootAccess> scan(scan_cache.table);
            if(with_scan){boot.continuation_context=&scan;boot.continuation=sc::Collector<PciConfigAccess,BootAccess>::continue_scan;}
            next=boot.run();summary=boot.nvm;runtime=boot.summary;scanned=scan.summary;}
        else if(with_nvm){nv::Readout<PciConfigAccess,BootAccess> boot(pci,access,selected,firmware,memory,dma,bytes);
            next=boot.run();summary=boot.summary;}
        else{fw::Bootstrap<PciConfigAccess,BootAccess> boot(pci,access,selected,firmware,memory,dma);next=boot.run();}
        if(dma&&!next.dma_exposed){free_phys_pages(dma,pages);dma=0;}
        {IrqSpinGuard guard(boot_lock);firmware_result=next;nvm_summary=summary;runtime_summary=runtime;scan_summary=scanned;
            if(with_scan){scan_cache.finish(next.stage==fw::passed&&next.dma_disabled&&scanned.complete);if(!scan_owner_alive())scan_cache.release();}
            busy=false;}
        publish_report();print((char*)(next.stage==fw::passed?(with_scan?"Wi-Fi: passive scan complete; DMA stopped; use net wifi networks":with_runtime?"Wi-Fi: runtime checkpoint passed; DMA stopped":with_nvm?"Wi-Fi: NVM checkpoint passed; DMA stopped":"Wi-Fi: INIT firmware ALIVE; DMA stopped"):
            "Wi-Fi: checkpoint failed; see /run/wifi.txt"));
    }
}
}
#endif
