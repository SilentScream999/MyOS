#ifndef WYZAR_IWL8265_DRIVER_H
#define WYZAR_IWL8265_DRIVER_H
#include "../net/iwl8265_probe.h"
#include "../net/iwl8265_boot.h"
#include "../net/iwl8265_nvm.h"
#include "../net/iwl8265_runtime.h"
#include "../net/iwl8265_scan.h"
#include "../net/iwl8265_association.h"
#include "../net/wifi_scan_cache.h"
#include "../net/wifi_session.h"
#include "../net/wifi_data.h"
#include "../fs/runtime_report.h"
#include "pci_config.h"
#include "../arch/tpm_inventory.h"

namespace wifi {
static const char* tpm_probe="unprobed transport";
static tpm_inventory::Interface tpm_interface=tpm_inventory::absent;
static bool disabled=false;
namespace fw=net::iwl8265::fw;
namespace nv=fw::nvm;
namespace rt=fw::runtime;
namespace sc=fw::scan;
namespace association=fw::association;
extern "C" const uint8_t wyzar_iwl8265_firmware_start[],wyzar_iwl8265_firmware_end[];
static constexpr uint64_t mmio_base=0xffff8c0000100000ull;
static NetworkDevice selected{};static PciConfigAccess pci;
static bool found=false,ran=false;
static net::iwl8265::Result result;
static RuntimeReport<4096> report;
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
static association::Summary association_summary;
// Keep only numeric diagnostics across attempts on this boot.
struct ConnectionFailure {unsigned count,error,stage,command,rx,tx;fw::association::TxKind kind;unsigned status;};
static ConnectionFailure last_failure{};
static net::wifi::ScanCache scan_cache;
static net::wifi::Session session;
static NetworkWifiEapol session_transfer;
static net::wifi::DataPipe data_pipe;
static net::wifi::IPv4Probe data_protocol;
static NetworkWifiData data_transfer;
static bool requested_nvm=false,requested_runtime=false,requested_scan=false,requested_survey=false;
static bool requested_association=false,requested_handshake=false,requested_network=false,stop_requested=false;static int chosen_index=-2;static unsigned chosen_live_index=0;
static bool pending=false,busy=false,attempted=false,sleeping=false;
static bool resume_pending=false;
// Keep the initiating picker epoch across service retries. Explicit radio
// changes and manual scans revoke its one-shot discovery refresh.
static uint32_t picker_epoch=0,picker_pid=0;
static bool requested_connection=false,connected=false,selected_wireless=false,reconnect_requested=false;
static unsigned dma_capacity=0;static uint64_t owner_activity=0;
// Hooks run outside boot_lock. The shared network service may acquire its own
// lock and emit back through DataPipe; lock order is network -> boot only.
static bool (*link_hook)(bool,const uint8_t*)=nullptr;
static void (*receive_hook)(const uint8_t*,unsigned)=nullptr;
static net::DhcpCounts dhcp_counts{};
static void (*tick_hook)(NetworkWifiDataInfo&,net::DhcpCounts&)=nullptr;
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
    void sleep_tick(){task_sleep_ms(1);}
    bool map(uint64_t physical){TtyIrqGuard guard;map_mmio_region(physical,mmio_base,8192);return true;}
    uint64_t now_us(){return _usb_rdtsc()/cycles_per_us;}
    void publish(){asm volatile("mfence":::"memory");}
    void acquire(){asm volatile("lfence":::"memory");}
};
__attribute__((noinline)) static void publish_report(){
    fw::BootResult boot;nv::Summary nvm;rt::Summary runtime;sc::Summary scan;association::Summary assoc;bool with_nvm,with_runtime,with_scan,with_survey,with_association,with_handshake;
    unsigned security_state,security_rx,security_tx;bool security_confirmed;
    NetworkWifiDataInfo data_status;bool with_network;ConnectionFailure previous;
    {IrqSpinGuard guard(boot_lock);boot=firmware_result;nvm=nvm_summary;runtime=runtime_summary;scan=scan_summary;assoc=association_summary;with_nvm=requested_nvm;with_runtime=requested_runtime;with_scan=requested_scan;with_survey=requested_survey;with_association=requested_association;}
    {IrqSpinGuard guard(boot_lock);with_handshake=requested_handshake;security_state=session.state;security_rx=session.received;security_tx=session.acked;security_confirmed=session.confirmed;}
    net::DhcpCounts counts{};bool with_connection;
    {IrqSpinGuard guard(boot_lock);data_status=data_pipe.info;with_network=requested_network;previous=last_failure;counts=dhcp_counts;with_connection=requested_connection;}
    char text[4096]{};unsigned length=0;
    auto append=[&](const char* value){while(*value&&length+1<sizeof(text))text[length++]=*value++;text[length]=0;};
    auto hex=[&](uint32_t value,unsigned digits){const char* alphabet="0123456789abcdef";
        for(unsigned i=digits;i;--i){char part[2]={alphabet[(value>>((i-1)*4))&15],0};append(part);}};
    append("Wyzar Wi-Fi bring-up v1\nRegister values are a boot snapshot; connection fields update at checkpoints.\n");
    append("TPM2 interface: ");append(tpm_inventory::name(tpm_interface));append(" (credentials in RAM only)\n");
    append("TPM2 capabilities: ");append(tpm_probe);append("\n");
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
        if(previous.count){
            append("\nLast connection failure this boot: ");append(fw::boot_error_text(previous.error));
            append("\nFailures/stage/command/EAPOL RX/TX (hex): ");hex(previous.count,4);append("/");hex(previous.stage,2);
            append("/");hex(previous.command,2);append("/");hex(previous.rx,4);append("/");hex(previous.tx,4);
            if(previous.command==0x1c){
                append("\nLast failed TX frame/status (hex): ");append(fw::association::tx_name(previous.kind));append("/");hex(previous.status,4);
            }
        }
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
                append("\nHost country: CA (dual-band, 20 MHz)");
                append("\nRegulatory discovery: ");append(runtime.regulatory_ready?"passed":"not completed");
                append("\nRegulatory status/count/bytes/domain (hex): ");hex(runtime.regulatory_status,8);append("/");hex(runtime.regulatory_channels,4);append("/");hex(runtime.regulatory_bytes,4);append("/");hex(runtime.firmware_country,4);
                append("\nRegulatory source/capabilities (hex): ");hex(runtime.firmware_source,2);append("/");hex(runtime.firmware_capabilities,2);
                append("\nChannel masks FW valid/active/NVM active (hex): ");hex(runtime.valid_mask,4);append("/");hex(runtime.firmware_active_mask,4);append("/");hex(runtime.nvm_active_mask,4);
                append("\nChannel masks FW 20MHz/NVM 20MHz/restricted (hex): ");hex(runtime.width20_mask,4);append("/");hex(runtime.nvm_width20_mask,4);append("/");hex(runtime.restricted_mask,4);
                if(runtime.regulatory_ready){
                    char country[3]={(char)(runtime.firmware_country>>8),(char)runtime.firmware_country,0};
                    append("\nFirmware domain: ");append(runtime.firmware_country?country:"00");
                    append("\nPassive/active candidate channels (hex): ");hex(runtime.scannable,2);append("/");hex(runtime.active,2);
                }
                if(!with_scan)append("\nNo scan, association or network-data command was sent.");
            }
            if(with_scan){
                append("\nPassive scan: ");append(scan.complete&&scan.passes==(with_survey?3u:1u)?"passed":boot.stage==fw::failed?"failed":"running");
                append("\nScan setup/auxiliary: ");append(scan.configured?"ready":"incomplete");append("/");append(scan.auxiliary?"ready":"incomplete");
                append("\nScan command/status/channels (hex): ");hex(scan.last_command,2);append("/");hex(scan.status,2);append("/");hex(scan.channels,2);
                append("\nAux station API/bytes/status (hex): ");hex(scan.station_version,2);append("/");hex(scan.station_bytes,2);append("/");hex(scan.station_status,8);
                append("\nRX frames/beacons/CRC drops/malformed (hex): ");hex(scan.frames,8);append("/");hex(scan.beacons,8);append("/");hex(scan.crc_dropped,8);append("/");hex(scan.malformed,8);
                append("\nRX unsupported padded frames (hex): ");hex(scan.unsupported_padding,8);
                append("\nNetworks/WPA2-CCMP/MCC hints (hex): ");hex(scan.networks,2);append("/");hex(scan.supported,2);append("/");hex(scan.mcc_updates,4);
                append("\nPassive passes/last MCC/source (hex): ");hex(scan.passes,2);append("/");hex(scan.last_hint_country,4);append("/");hex(scan.last_hint_source,2);
                append("\n5 GHz seen / eligible 5 GHz / eligible 2.4 GHz (hex): ");hex(scan.seen5,2);append("/");hex(scan.eligible5,2);append("/");hex(scan.eligible24,2);
                append("\n5 GHz channel OK/DFS/map (hex): ");hex(scan.allowed5,2);append("/");hex(scan.dfs5,2);append("/");hex(scan.map5,2);
                append("\n2.4 GHz seen/channel OK/metadata failures (hex): ");hex(scan.seen24,2);append("/");hex(scan.allowed24,2);append("/");hex(scan.metadata24,2);
                append("\nUniform flag 5/2.4 GHz (hex): ");hex(scan.uniform5,2);append("/");hex(scan.uniform24,2);
                append("\n5 GHz failures hidden/security/timing/rates (hex): ");hex(scan.hidden5,2);append("/");hex(scan.security5,2);append("/");hex(scan.timing5,2);append("/");hex(scan.rates5,2);
                append("\nIndoor-only candidates / CA indoor hints (hex): ");hex(scan.indoor_only,2);append("/");hex(scan.indoor_ca_hint,2);
                append("\nAP Country IE CA/other/absent (hex): ");hex(scan.country_match,2);append("/");hex(scan.country_other,2);append("/");hex(scan.country_absent,2);
                append("\nNetwork names and addresses omitted; results belong to the requesting process.");
                append(requested_connection?"\nWi-Fi connection; credentials, keys and network addresses omitted.":with_network?"\nEncrypted DHCP trial; credentials, keys and network addresses omitted.":with_handshake?"\nWPA2 handshake trial; credentials/keys stay in owner memory; no IPv4 data.":with_association?"\nAssociation trial management only; no WPA2 keys or network data.":"\nPassive requests only; no association or network-data command was sent.");
            }
            if(with_association){
                const char* phases[]={"not started","waiting for local selection","configuring MAC/PHY","authenticating","associating","completed (disconnected)","failed","WPA2 handshake","encrypted DHCP/ARP"};
                append("\nAssociation trial: ");append(assoc.phase<9?phases[assoc.phase]:"unknown");
                append("\nAssociation candidates/channel/last command (hex): ");hex(assoc.candidates,2);append("/");hex(assoc.channel,2);append("/");hex(assoc.last_command,2);
                append("\nMAC/binding/session protection: ");append(assoc.mac_ready?"yes/":"no/");append(assoc.binding_ready?"yes/":"no/");append(assoc.event_ready?"yes":"no");
                append("\nSession reply bytes/flags/status/type/MAC context/error (hex): ");hex(assoc.event_reply_bytes,4);append("/");hex(assoc.event_reply_flags,2);append("/");hex(assoc.event_reply_status,8);append("/");hex(assoc.event_reply_type,8);append("/");hex(assoc.event_reply_mac,8);append("/");hex(assoc.event_reply_error,2);
                append("\nAuthentication/association: ");append(assoc.authenticated?"yes/":"no/");append(assoc.associated?"yes":"no");
                append("\nAP auth/assoc status and AID (hex): ");hex(assoc.auth_status,4);append("/");hex(assoc.assoc_status,4);append("/");hex(assoc.aid,4);
                append("\nManagement TX count/last TX status (hex): ");hex(assoc.tx_packets,4);append("/");hex(assoc.tx_status,4);
                append("\nData retry losses/last status (hex): ");hex(assoc.data_losses,4);append("/");hex(assoc.last_loss_status,4);
                if(with_handshake){append("\nWPA2 session state/EAPOL RX/TX (hex): ");hex(security_state,2);append("/");hex(security_rx,4);append("/");hex(security_tx,4);append("\nOwner confirmed WPA2 key installation: ");append(security_confirmed?"yes":"no");}
                if(with_network){
                    append("\nAssociated MAC/quota/protection released: ");append(assoc.associated_mac?"yes/":"no/");append(assoc.quota_ready?"yes/":"no/");append(assoc.event_released?"yes":"no");
                    append("\nEncrypted data phase/DHCP/flags (hex): ");hex(data_status.phase,2);append("/");hex(data_status.dhcp_state,2);append("/");hex(data_status.flags,2);
                    if(with_connection){
                        append("\nDHCP replies/offers/ACK/NAK/conflicts (hex): ");hex(counts.replies,4);append("/");hex(counts.offers,4);
                        append("/");hex(counts.acks,4);append("/");hex(counts.naks,4);append("/");hex(counts.conflicts,4);
                    }
                    append("\nEthernet TX/air TX/air RX/Ethernet RX/drops (hex): ");hex(data_status.ethernet_tx,4);append("/");hex(data_status.air_tx,4);append("/");hex(data_status.air_rx,4);append("/");hex(data_status.ethernet_rx,4);append("/");hex(data_status.dropped,4);
                }
                if(assoc.phase==association::waiting_selection)append("\nFirmware remains running for up to 60 seconds. Use net wifi networks, then net wifi choose <number>, or net wifi stop.");
            }
        }
        append("\n");
    }
    if(boot.stage==fw::idle)append("No firmware or DMA queues started. ");
    else if(boot.stage==fw::passed||boot.stage==fw::failed)append(requested_connection?"Connection retries require verified DMA shutdown. ":"One diagnostic firmware attempt per boot; published DMA pages retained until reboot. ");
    append("Use Settings > Network > Wi-Fi to connect.\n");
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
static bool begin_sleep(){
    {IrqSpinGuard guard(boot_lock);if(sleeping)return false;sleeping=true;picker_epoch=0;
        if(busy&&requested_connection){
            // Latch the reconnect intent even if the owner next runs after wake.
            if(connected&&!stop_requested)reconnect_requested=true;
            stop_requested=true;
        }}
    for(unsigned i=0;i<600;++i){
        {IrqSpinGuard guard(boot_lock);if(!busy&&!pending){if(!firmware_result.safe_to_retry()){sleeping=false;return false;}scan_cache.release();return true;}
            if(!requested_connection){sleeping=false;return false;}}
        task_sleep_ms(5);
    }{IrqSpinGuard guard(boot_lock);sleeping=false;}return false;
}
static void end_sleep(){IrqSpinGuard guard(boot_lock);resume_pending=found;sleeping=false;}
static bool scan_owner_alive(){
    Task* task=g_task_list;if(task)do{if(task->pid==scan_cache.owner&&task->state!=TaskState::DEAD)return true;task=task->next;}while(task&&task!=g_task_list);return false;
}
static int64_t scan_results(uint32_t pid,NetworkWifiScanQuery& query){
    IrqSpinGuard guard(boot_lock);
    if(scan_cache.owner&&!busy&&!scan_owner_alive())scan_cache.release();
    return scan_cache.query(pid,query);
}
static int64_t choose_target(uint32_t pid,const NetworkWifiSelection& request){
    if(request.version!=1||request.reserved)return -1;
    IrqSpinGuard guard(boot_lock);
    if(!requested_association||!busy)return -3;
    if(scan_cache.owner!=pid||association_summary.phase!=association::waiting_selection||chosen_index>=0)return -2;
    if(request.generation!=scan_cache.generation)return -6;
    if(request.index>=scan_cache.table.count||!scan_cache.table.entries[request.index].initial_join_allowed)return -1;
    chosen_index=(int)request.index;chosen_live_index=request.index;return 0;
}
static int64_t public_status(NetworkWifiStatus& output,bool* address_ready=nullptr,uint32_t caller=0){
    if(output.version!=1||output.reserved)return -1;IrqSpinGuard guard(boot_lock);
    output={};output.version=1;output.available=found&&result.complete&&result.restored;
    output.busy=busy;output.state=connected?NET_WIFI_SESSION_NETWORKING:busy?session.state:session.state==NET_WIFI_SESSION_FAILED?NET_WIFI_SESSION_FAILED:NET_WIFI_SESSION_IDLE;
    if(address_ready)*address_ready=selected_wireless&&(data_pipe.info.flags&NET_WIFI_DATA_DHCP_BOUND);
    if(picker_epoch&&!busy&&!connected&&caller!=session.owner&&scan_owner_alive()){
        output.busy=1;output.state=NET_WIFI_SESSION_RECONNECTING;
    }else if(picker_epoch&&!busy&&session.state==NET_WIFI_SESSION_RECONNECTING)
        output.state=NET_WIFI_SESSION_FAILED;
    output.error=session.error;output.selected=selected_wireless;output.sleeping=sleeping;output.generation=session.generation;
    if(disabled){output.state=NET_WIFI_SESSION_DISABLED;output.selected=0;return 0;}
    if(connected&&chosen_live_index<scan_cache.table.count){const auto& row=scan_cache.table.entries[chosen_live_index];output.channel=row.channel;output.signal_dbm=row.signal_dbm;output.ssid_length=row.ssid_length;output.security=(unsigned)row.security;net::copy(output.ssid,row.ssid,row.ssid_length);}
    return 0;
}
static int64_t disconnect(){IrqSpinGuard guard(boot_lock);
    picker_epoch=0;
    if(requested_connection){
        // Explicit disconnect/Ethernet intent supersedes both an active job
        // and an owner's delayed RAM-only retry, under the same epoch lock.
        if(!++scan_cache.generation)++scan_cache.generation;session.generation=scan_cache.generation;reconnect_requested=false;
        if(!busy)return 0;
    }else if(!busy)return -3;
    stop_requested=true;return 0;
}
static void set_enabled(bool enabled){
    IrqSpinGuard guard(boot_lock);
    if(disabled==!enabled||!found)return;
    disabled=!enabled;
    if(disabled)disconnect(); // Recursive boot lock covers cancellation and epoch invalidation.
}
static int64_t reconnect(){IrqSpinGuard guard(boot_lock);if(disabled||!busy||!requested_connection||!connected)return -3;reconnect_requested=stop_requested=true;return 0;}
static int64_t stop_association(uint32_t pid){IrqSpinGuard guard(boot_lock);
    if(!requested_association||!busy)return -3;if(scan_cache.owner!=pid)return -2;stop_requested=true;return 0;
}
__attribute__((noinline)) static int64_t session_control(uint32_t pid,uint64_t action,void* buffer){
    IrqSpinGuard guard(boot_lock);
    if(action==NET_WIFI_HANDSHAKE_DONE)return requested_handshake?session.done(pid):-3;
    if(action==NET_WIFI_SESSION_GET){
        NetworkWifiSessionInfo info;net::copy(&info,buffer,sizeof(info));
        if(info.version!=1||info.reserved||info.padding[0]||info.padding[1])return -1;
        int access=session.allowed(pid,info.generation);if(access)return access;
        unsigned index=info.index;info={};info.version=1;info.index=index;info.generation=session.generation;info.state=session.state;
        info.tx_acked=session.acked;info.rx_packets=session.received;info.error=session.error;
        if(session.state==NET_WIFI_SESSION_SELECTING||session.state==NET_WIFI_SESSION_RUNNING||session.state==NET_WIFI_SESSION_NETWORKING){
            if(scan_cache.state!=NET_WIFI_SCAN_READY)return -2;
            if(index>=scan_cache.table.count)return -1;
            for(unsigned i=0;i<6;++i)info.local_address[i]=session.local_address[i];
            auto& bss=scan_cache.table.entries[index];info.rsn_bytes=bss.rsn_bytes;
            for(unsigned i=0;i<bss.rsn_bytes&&i<sizeof(info.rsn_ie);++i)info.rsn_ie[i]=bss.rsn_ie[i];
        }
        net::copy(buffer,&info,sizeof(info));net::wifi::private_clear(&info,sizeof(info));return 0;
    }
    net::copy(&session_transfer,buffer,sizeof(session_transfer));
    int result=action==NET_WIFI_EAPOL_SEND?session.push_tx(pid,session_transfer):session.pop_rx(pid,session_transfer);
    if(action==NET_WIFI_EAPOL_RECV&&result>=0)net::copy(buffer,&session_transfer,sizeof(session_transfer));
    net::wifi::private_clear(&session_transfer,sizeof(session_transfer));return result;
}
__attribute__((noinline)) static int64_t data_control(uint32_t pid,uint64_t action,void* buffer){
    IrqSpinGuard guard(boot_lock);if(pid==session.owner)owner_activity=g_tick_count;
    if(action==NET_WIFI_DATA_INFO){NetworkWifiDataInfo info;net::copy(&info,buffer,sizeof(info));
        if(info.version!=1||info.reserved)return -1;int access=data_pipe.access(pid,info.generation);if(access)return access;
        info=data_pipe.info;
        if(session.persistent&&session.state==NET_WIFI_SESSION_NETWORKING&&
           session.generation==info.generation&&session.owner==pid&&data_pipe.ready&&!data_pipe.closed){
            info.flags|=NET_WIFI_DATA_QUEUE_VALID;
            if(session.count||data_pipe.air_in.count||data_pipe.ethernet_out.count)info.flags|=NET_WIFI_DATA_QUEUE_PENDING;
        }
        net::copy(buffer,&info,sizeof(info));return 0;}
    net::copy(&data_transfer,buffer,sizeof(data_transfer));int result=data_pipe.transfer(pid,action,data_transfer);
    if((action==NET_WIFI_ETH_GET||action==NET_WIFI_AIR_GET)&&result>=0)net::copy(buffer,&data_transfer,sizeof(data_transfer));
    net::wifi::private_clear(&data_transfer,sizeof(data_transfer));return result;
}
__attribute__((noinline)) static int64_t request_firmware(bool with_nvm=false,bool with_runtime=false,bool with_scan=false,uint32_t owner=0,bool with_survey=false,bool with_association=false,bool with_handshake=false,bool with_network=false,bool with_connection=false,uint32_t expected_generation=0,bool automatic=false){
    with_network|=with_connection;
    with_handshake|=with_network;
    with_association|=with_handshake;
    with_survey|=with_association;
    with_scan|=with_survey;
    with_runtime|=with_scan;with_nvm|=with_runtime;
    {IrqSpinGuard guard(boot_lock);
        if(automatic&&(!requested_connection||session.owner!=owner||session.generation!=expected_generation))return -6;
        if(expected_generation&&!automatic&&
           (picker_epoch!=expected_generation||picker_pid!=owner||scan_owner_alive()||
            (session.state!=NET_WIFI_SESSION_FAILED&&session.state!=NET_WIFI_SESSION_RECONNECTING)))return -6;
        if(disabled)return -8;
        if(!found||!result.complete||!result.restored)return -3;
        if(firmware_error!=fw::valid||(with_runtime&&!runtime_valid))return -5;
        if(with_scan&&(!owner||runtime_metadata.scan_version!=7||runtime_metadata.scan_config_version!=2||runtime_metadata.scan_channels<rt::survey_count||runtime_metadata.scan_channels>64))return -5;
        if(busy||pending||sleeping||(attempted&&!with_connection))return -2;
        if(attempted&&!firmware_result.safe_to_retry())return -7;
        if(!automatic)picker_epoch=0;
        requested_nvm=with_nvm;requested_runtime=with_runtime;requested_scan=with_scan;requested_survey=with_survey;requested_association=with_association;
        requested_handshake=with_handshake;
        requested_network=with_network;requested_connection=with_connection;owner_activity=g_tick_count;dhcp_counts={};
        stop_requested=reconnect_requested=false;chosen_index=-2;nvm_summary={};runtime_summary={};scan_summary={};association_summary={};
        if(with_scan)scan_cache.begin(owner);else scan_cache.release();
        if(with_handshake){session.begin(owner,scan_cache.generation);session.persistent=with_connection;}
        attempted=pending=busy=true;firmware_result={};firmware_result.stage=fw::queued;
        if(service_thread&&service_thread->state==TaskState::BLOCKED){service_thread->wake_at_tick=0;service_thread->state=TaskState::READY;}
    }
    publish_report();return 0;
}
using AssociationTrial=association::Trial<PciConfigAccess,BootAccess>;
static int receive_eapol(void*,const uint8_t* bytes,unsigned length){IrqSpinGuard guard(boot_lock);return session.push_rx(bytes,length);}
static int receive_air(void*,const uint8_t* bytes,unsigned length){IrqSpinGuard guard(boot_lock);return data_pipe.incoming_air(bytes,length);}
static bool emit_ethernet(void*,const uint8_t* bytes,unsigned length){IrqSpinGuard guard(boot_lock);return data_pipe.emit(bytes,length);}
static bool run_connected(AssociationTrial& trial){
    if(!link_hook||!receive_hook||!tick_hook||!link_hook(true,trial.runtime->address))return trial.error(fw::association_cancelled);
    struct Detach {~Detach(){if(link_hook)link_hook(false,nullptr);IrqSpinGuard guard(boot_lock);connected=false;}} detach;
    // The owner may select this interface as soon as NETWORKING is visible.
    {IrqSpinGuard guard(boot_lock);connected=true;owner_activity=g_tick_count;firmware_result=trial.transport->result;
        session.state=NET_WIFI_SESSION_NETWORKING;}
    publish_report();uint64_t last_gate=0,fast_until=0;unsigned last_flags=~0u,last_dhcp=~0u;
    for(;;){
        bool cancelled;unsigned air_bytes=0;
        {IrqSpinGuard guard(boot_lock);cancelled=stop_requested||!scan_owner_alive()||g_tick_count-owner_activity>5000;}
        if(cancelled)return true; // intentional disconnect still deauthenticates and verifies stop
        NetworkWifiDataInfo state{};net::DhcpCounts counts{};tick_hook(state,counts);
        {IrqSpinGuard guard(boot_lock);dhcp_counts=counts;data_pipe.info.dhcp_state=state.dhcp_state;data_pipe.info.flags=3|state.flags;}
        if(last_flags!=state.flags||last_dhcp!=state.dhcp_state){last_flags=state.flags;last_dhcp=state.dhcp_state;publish_report();}
        // Keep individual hardware operations bounded while the connection has
        // no total lifetime limit. Beacon loss/radio disable abort the session.
        trial.transport->began=trial.runtime->io.now_us();trial.transport->deadline_us=3000000;
        if(g_tick_count-last_gate>=500){last_gate=g_tick_count;if(!trial.gate())return false;
            {IrqSpinGuard guard(boot_lock);if(chosen_live_index<scan_cache.table.count)scan_cache.table.entries[chosen_live_index].signal_dbm=trial.target.signal_dbm;}
            if(trial.runtime->io.now_us()-trial.beacon_received_at>5000000)return trial.error(fw::association_timeout);}
        {IrqSpinGuard guard(boot_lock);air_bytes=data_pipe.air_out.bytes;if(air_bytes){net::copy(trial.frame,data_pipe.air_out.data,air_bytes);net::wifi::private_clear(&data_pipe.air_out,sizeof(data_pipe.air_out));}}
        if(air_bytes){
            trial.frame_bytes=air_bytes;
            if(!trial.transmit(true))return false;
            IrqSpinGuard guard(boot_lock);
            if(trial.consecutive_losses)++data_pipe.info.dropped;
            else ++data_pipe.info.air_tx;
        }
        if(!trial.transport->poll_notifications())return false;
        // Beacons alone shouldn't keep a quiet connection at the burst rate.
        {IrqSpinGuard guard(boot_lock);
            if(air_bytes||data_pipe.air_out.bytes||data_pipe.air_in.count||session.count)
                fast_until=g_tick_count+8;
        }
        task_sleep_ms(g_tick_count<fast_until?1:6);
    }
}
static bool run_data(AssociationTrial& trial){
    {IrqSpinGuard guard(boot_lock);data_pipe.begin(session.owner,session.generation,trial.runtime->address,trial.target.bssid);}
    if(!trial.promote_mac())return false;
    {IrqSpinGuard guard(boot_lock);data_pipe.ready=true;data_pipe.info.phase=2;data_pipe.info.flags=NET_WIFI_DATA_MAC_READY|NET_WIFI_DATA_QUOTA_READY;
        if(!requested_connection)session.state=NET_WIFI_SESSION_NETWORKING;}
    trial.transport->began=trial.runtime->io.now_us();trial.transport->deadline_us=22000000;trial.transport->result.stage=fw::wireless_data_wait;
    if(requested_connection)return run_connected(trial);
    data_protocol.begin(trial.runtime->address,nullptr,emit_ethernet,g_tick_count);publish_report();unsigned last_flags=0,last_dhcp=0;
    while(trial.runtime->io.now_us()-trial.transport->began<20000000){
        bool cancelled=false,rekey=false;unsigned plain_bytes=0;
        {IrqSpinGuard guard(boot_lock);cancelled=stop_requested||!scan_owner_alive();rekey=session.count!=0;
            plain_bytes=data_pipe.ethernet_in.bytes;
            if(plain_bytes){for(unsigned i=0;i<plain_bytes;++i)trial.frame[i]=data_pipe.ethernet_in.data[i];net::wifi::private_clear(&data_pipe.ethernet_in,sizeof(data_pipe.ethernet_in));++data_pipe.info.ethernet_rx;}}
        if(cancelled)return trial.error(fw::association_cancelled);if(rekey)return trial.error(fw::wireless_rekey);
        if(plain_bytes)data_protocol.receive(trial.frame,plain_bytes,g_tick_count);data_protocol.tick(g_tick_count);
        unsigned flags=NET_WIFI_DATA_MAC_READY|NET_WIFI_DATA_QUOTA_READY;
        if(data_protocol.bound())flags|=NET_WIFI_DATA_DHCP_BOUND;if(data_protocol.gateway_ready())flags|=NET_WIFI_DATA_GATEWAY_READY;
        bool complete=false;unsigned air_bytes=0;
        {IrqSpinGuard guard(boot_lock);data_pipe.info.flags=flags;data_pipe.info.dhcp_state=data_protocol.services.dhcp_state;
            air_bytes=data_pipe.air_out.bytes;
            if(air_bytes){for(unsigned i=0;i<air_bytes;++i)trial.frame[i]=data_pipe.air_out.data[i];net::wifi::private_clear(&data_pipe.air_out,sizeof(data_pipe.air_out));}
            else if(data_protocol.bound()&&data_protocol.gateway_ready()){data_pipe.closed=true;complete=true;}}
        if(flags!=last_flags||last_dhcp!=(unsigned)data_protocol.services.dhcp_state){last_flags=flags;last_dhcp=data_protocol.services.dhcp_state;publish_report();}
        if(complete)return true;
        if(air_bytes){trial.frame_bytes=air_bytes;if(!trial.transmit())return false;{IrqSpinGuard guard(boot_lock);++data_pipe.info.air_tx;}}
        if(!trial.transport->poll_notifications())return false;task_sleep_ms(1);
    }return trial.error(fw::wireless_data_timeout);
}
static bool run_handshake(void*,AssociationTrial& trial){
    {IrqSpinGuard guard(boot_lock);session.state=NET_WIFI_SESSION_RUNNING;}
    publish_report();
    for(;;){
        bool done=false,pending_tx=false,stopped=false;
        {IrqSpinGuard guard(boot_lock);
            stopped=stop_requested||!scan_owner_alive();
            done=session.confirmed;pending_tx=session.tx.bytes!=0;
            if(pending_tx){trial.management(8);trial.frame[1]=1;
                const uint8_t snap[8]={0xaa,0xaa,3,0,0,0,0x88,0x8e};for(unsigned i=0;i<8;++i)trial.frame[24+i]=snap[i];
                for(unsigned i=0;i<session.tx.bytes;++i)trial.frame[32+i]=session.tx.data[i];trial.frame_bytes=32+session.tx.bytes;
                net::wifi::private_clear(&session.tx,sizeof(session.tx));}
        }
        if(stopped)return trial.error(fw::association_cancelled);
        if(done)return requested_network?run_data(trial):true;
        if(pending_tx){if(!trial.transmit())return false;{IrqSpinGuard guard(boot_lock);++session.acked;}publish_report();}
        if(!trial.transport->poll_notifications())return false;task_sleep_ms(1);
    }
}
static int association_selection(void*){IrqSpinGuard guard(boot_lock);
    if(stop_requested||!scan_owner_alive())return -1;int index=chosen_index;chosen_index=-2;
    if(index>=0)association_summary.phase=association::configuring;return index;
}
static bool association_cancelled(void*){IrqSpinGuard guard(boot_lock);return stop_requested||!scan_owner_alive();}
static void association_pause(void*){task_sleep_ms(5);}
static void association_progress(void*,AssociationTrial& trial,rt::Checkpoint<PciConfigAccess,BootAccess>& runtime,nv::Readout<PciConfigAccess,BootAccess>& transport){
    {IrqSpinGuard guard(boot_lock);firmware_result=transport.result;nvm_summary=runtime.nvm;runtime_summary=runtime.summary;scan_summary=trial.scanner.summary;association_summary=trial.summary;
        if(trial.summary.phase==association::waiting_selection){
            if(requested_handshake)for(unsigned i=0;i<6;++i)session.local_address[i]=runtime.address[i];
            scan_cache.finish(true);}}
    publish_report();
}
static void service(){
    {IrqSpinGuard guard(boot_lock);service_thread=g_current_task;}asm volatile("sti":::"memory");
    for(;;){bool work=false;
        {IrqSpinGuard guard(boot_lock);work=pending;pending=false;
            if(!work){service_thread->wake_at_tick=0;service_thread->state=TaskState::BLOCKED;}}
        if(!work){TtyIrqGuard guard;while(service_thread->state==TaskState::BLOCKED){schedule();if(service_thread->state==TaskState::BLOCKED)scheduler_idle_halt();}continue;}
        {IrqSpinGuard guard(boot_lock);firmware_result.stage=fw::preparing;}publish_report();
        BootAccess access;access.cycles_per_us=_usb_tsc_hz()/1000000;if(!access.cycles_per_us)access.cycles_per_us=3000;
        if(resume_pending){
            if(!fw::resume_pci(selected,pci,access)){
                {IrqSpinGuard guard(boot_lock);
                    firmware_result.error=fw::bad_pci;firmware_result.last_stage=fw::preparing;firmware_result.stage=fw::failed;
                    if(requested_handshake)session.finish(false,fw::bad_pci);
                    if(requested_scan)scan_cache.finish(false);
                    busy=false;
                }
                publish_report();continue;
            }
            resume_pending=false;
        }
        bool with_nvm,with_runtime,with_scan,with_survey,with_association;{IrqSpinGuard guard(boot_lock);with_nvm=requested_nvm;with_runtime=requested_runtime;with_scan=requested_scan;with_survey=requested_survey;with_association=requested_association;}
        unsigned bytes=with_runtime?rt::allocation_bytes(firmware,operational):with_nvm?nv::allocation_bytes(firmware):fw::dma_bytes;
        unsigned pages=bytes/4096;
        if(!dma){dma=pages?alloc_phys_pages(pages):0;dma_capacity=bytes;}
        else if(bytes>dma_capacity){IrqSpinGuard guard(boot_lock);firmware_result.error=fw::bad_dma;firmware_result.stage=fw::failed;busy=false;session.finish(false,fw::bad_dma);continue;}
        uint8_t* memory=dma?(uint8_t*)(HHDM+dma):nullptr;
        fw::BootResult next;nv::Summary summary{};rt::Summary runtime{};sc::Summary scanned{};association::Summary associated{};
        if(with_runtime){const char country[2]={'C','A'};
            rt::Checkpoint<PciConfigAccess,BootAccess> boot(pci,access,selected,firmware,operational,runtime_metadata,memory,dma,bytes,country);
            sc::Collector<PciConfigAccess,BootAccess> scan(scan_cache.table);
            scan.requested_passes=with_survey?3:1;
            AssociationTrial trial(scan_cache.table);trial.progress=association_progress;trial.selection=association_selection;trial.cancelled=association_cancelled;trial.pause=association_pause;
            if(requested_handshake){trial.after_association=run_handshake;trial.eapol_received=receive_eapol;}
            if(requested_network)trial.air_received=receive_air;
            if(with_association){boot.continuation_context=&trial;boot.continuation=AssociationTrial::continue_trial;}
            else if(with_scan){boot.continuation_context=&scan;boot.continuation=sc::Collector<PciConfigAccess,BootAccess>::continue_scan;}
            next=boot.run();summary=boot.nvm;runtime=boot.summary;scanned=with_association?trial.scanner.summary:scan.summary;associated=trial.summary;}
        else if(with_nvm){nv::Readout<PciConfigAccess,BootAccess> boot(pci,access,selected,firmware,memory,dma,bytes);
            next=boot.run();summary=boot.summary;}
        else{fw::Bootstrap<PciConfigAccess,BootAccess> boot(pci,access,selected,firmware,memory,dma);next=boot.run();}
        if(dma&&!next.dma_exposed){free_phys_pages(dma,pages);dma=0;dma_capacity=0;}
        if(requested_network)data_protocol.clear();
        {IrqSpinGuard guard(boot_lock);firmware_result=next;nvm_summary=summary;runtime_summary=runtime;scan_summary=scanned;association_summary=associated;
            if(requested_connection&&next.error&&!(stop_requested&&next.error==fw::association_cancelled))
                last_failure={last_failure.count+1,next.error,next.last_stage,associated.last_command,session.received,session.acked,associated.tx_kind,associated.tx_status};
            if(requested_network)data_pipe.finish(next.stage==fw::passed&&next.dma_disabled,next.error);
            if(requested_handshake)session.finish(next.stage==fw::passed&&session.confirmed&&next.dma_disabled,next.error);
            if(requested_connection&&next.dma_disabled&&(reconnect_requested||
                (!stop_requested&&next.error==fw::association_transmit)))session.state=NET_WIFI_SESSION_RECONNECTING;
            if(with_scan){scan_cache.finish(next.stage==fw::passed&&next.dma_disabled&&scanned.complete);if(!scan_owner_alive())scan_cache.release();}
            busy=false;}
        publish_report();print((char*)(next.stage==fw::passed?(requested_connection?"Wi-Fi: connection stopped; deauthenticated; DMA stopped":requested_network?"Wi-Fi: encrypted DHCP/ARP trial passed; deauthenticated; DMA stopped":requested_handshake?"Wi-Fi: WPA2 handshake trial passed; deauthenticated; DMA stopped":with_association?"Wi-Fi: association trial passed; deauthenticated; DMA stopped; WPA2 link not started":with_scan?"Wi-Fi: passive scan complete; DMA stopped; use net wifi networks":with_runtime?"Wi-Fi: runtime checkpoint passed; DMA stopped":with_nvm?"Wi-Fi: NVM checkpoint passed; DMA stopped":"Wi-Fi: INIT firmware ALIVE; DMA stopped"):
            "Wi-Fi: checkpoint failed; see /run/wifi.txt"));
    }
}
}
#endif
