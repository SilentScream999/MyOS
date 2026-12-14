#ifndef WYZAR_BATTERY_ACPI_H
#define WYZAR_BATTERY_ACPI_H
#include <uacpi/uacpi.h>
#include <uacpi/utilities.h>
#include <uacpi/resources.h>
#include <uacpi/opregion.h>
#include <uacpi/context.h>
#include <uacpi/tables.h>
#include <uacpi/acpi.h>
#include <uacpi/event.h>
#include "battery.h"
#include "battery_ec_wait.h"
#include "thinkpad_audio.h"
#include "fn_trace.h"
#include "acpi_runtime_poll.h"
#include "acpi_alloc_cache.h"
#include "runtime_report.h"
extern "C" uacpi_bool wyzar_acpi_owns_global_lock(void);

// All AML runs on the BSP power worker (or the boot task before PCI setup).
// SCI dispatch runs on the worker. The validated E470 also has an IRQ9
// status observer; other machines retain polling. Never steal a shared IRQ.
namespace battery_acpi {
static uacpi_interrupt_handler sci=nullptr;
static void* sci_context=nullptr;
static bool power_button_pending=false;
static bool (*power_button_action)()=nullptr;
static uint64_t sci_dispatches=0,hkey_polls=0,worker_cpu_us=0,worker_loops=0;
static uint64_t max_event_cpu_us=0,max_event_elapsed_ms=0;
static uacpi_interrupt_ret power_button_event(void*){
    TtyIrqGuard guard;power_button_pending=true;
    return UACPI_INTERRUPT_HANDLED;
}
static void install_power_button(){
    acpi_fadt* fadt=nullptr;
    if(!sci||uacpi_table_fadt(&fadt)!=UACPI_STATUS_OK||!fadt||
       (fadt->flags&(ACPI_HW_REDUCED_ACPI|ACPI_PWR_BUTTON))||!fadt->pm1a_evt_blk)return;
    auto status=uacpi_clear_fixed_event(UACPI_FIXED_EVENT_POWER_BUTTON);
    if(status==UACPI_STATUS_OK)
        status=uacpi_install_fixed_event_handler(UACPI_FIXED_EVENT_POWER_BUTTON,power_button_event,nullptr);
    thinkpad_audio::log_result(status==UACPI_STATUS_OK,"Power: fixed power-button event enabled","Power: fixed power-button setup failed");
}
struct Work { Work* next;uacpi_work_handler handler;void* context;bool pending; };
static Work* work_head=nullptr,*work_tail=nullptr;
static void dispatch(){if(sci)sci(sci_context);}
static void drain(){
    for(unsigned i=0;i<64&&work_head;++i){
        Work* w=work_head;work_head=w->next;if(!work_head)work_tail=nullptr;
        auto handler=w->handler;void* context=w->context;w->pending=false;
        handler(context);
    }
}
struct Ec {uacpi_namespace_node* node;uint16_t data,control;bool failed;};
static Ec ecs[4]{};
static unsigned ec_count=0;
static Ec* interrupt_ec=nullptr;
static ThinkpadEcDelivery ec_delivery{};
static uint64_t ec_gpe_interrupts=0;
static bool ec_irq_reported=false;
static uint64_t ec_irq_rearms=0,ec_irq_idle_skips=0;
// IRQ9 does no AML, allocation, locks, or EC commands. Preserve short-lived
// SCI_EVT at interrupt time, then leave all dispatch to the serialized worker.
static void ec_sci_interrupt(){
    outb(PIC2_DATA,inb(PIC2_DATA)|2u);
    if(interrupt_ec)
        ec_delivery.interrupt(thinkpad_audio::ec_events,inb(interrupt_ec->control));
}
static uacpi_interrupt_ret ec_gpe_interrupt(uacpi_handle,uacpi_namespace_node*,uacpi_u16 idx){
    if(idx!=0x20||!interrupt_ec)return UACPI_INTERRUPT_NOT_HANDLED;
    ++ec_gpe_interrupts;
    thinkpad_audio::ec_input(interrupt_ec->control);
    uacpi_clear_gpe(nullptr,idx);
    return UACPI_INTERRUPT_HANDLED;
}
static void install_ec_events(){
    acpi_fadt* fadt=nullptr;
    if(!thinkpad_audio::hotkey_firmware()||!sci||g_irq_handlers[9]||
       !(inb(PIC2_DATA)&2)||uacpi_table_fadt(&fadt)!=UACPI_STATUS_OK||!fadt||
       fadt->sci_int!=9||fadt->gpe0_blk!=0x1880||fadt->gpe0_blk_len!=32)return;
    for(unsigned i=0;i<ec_count;++i){
        auto& ec=ecs[i];uacpi_u64 gpe=0;
        if(ec.data!=0x62||ec.control!=0x66||ec.failed||
           uacpi_eval_simple_integer(ec.node,"_GPE",&gpe)!=UACPI_STATUS_OK||gpe!=0x20)continue;
        auto status=uacpi_install_gpe_handler_raw(nullptr,0x20,UACPI_GPE_TRIGGERING_LEVEL,ec_gpe_interrupt,nullptr);
        if(status!=UACPI_STATUS_OK){thinkpad_audio::log_hex("EC events: GPE handler install failed",status);return;}
        interrupt_ec=&ec;
        status=uacpi_enable_gpe(nullptr,0x20);
        if(status!=UACPI_STATUS_OK){
            interrupt_ec=nullptr;uacpi_uninstall_gpe_handler(nullptr,0x20,ec_gpe_interrupt);
            thinkpad_audio::log_hex("EC events: GPE enable failed",status);return;
        }
        TtyIrqGuard guard;
        ec_delivery.installed=true;
        thinkpad_audio::sci_observer=ec_sci_interrupt;
        g_irq_handlers[9]=ec_sci_interrupt; // Remain masked until the worker is ready.
        POWER_DETAIL(print((char*)"EC events: native E470 GPE 0x20 handler installed; SCI IRQ9 deferred"));
        return;
    }
}
static void pause_ec_events(){
    TtyIrqGuard guard;
    if(ec_delivery.installed){ec_delivery.pause();outb(PIC2_DATA,inb(PIC2_DATA)|2u);}
}
static void finish_ec_events(bool healthy){
    TtyIrqGuard guard;
    if(!ec_delivery.installed)return;
    uint8_t mask=inb(PIC2_DATA);
    // The normal idle loop leaves an already armed level SCI alone. An
    // interrupt, suspend, failed EC or externally masked line still takes
    // the full path. Read the actual mask instead of caching hardware state.
    if(!ec_delivery.pending&&!ec_delivery.suspended&&healthy&&!(mask&2u)){
        ++ec_irq_idle_skips;return;
    }
    if(!(mask&2u))outb(PIC2_DATA,mask|2u);
    ec_delivery.serviced();
    if(!ec_delivery.may_arm(healthy))return;
    // ACPI SCI is level-triggered. Preserve the other ELCR/PIC bits.
    outb(0x4d1,inb(0x4d1)|2u);
    irq_register(9,ec_sci_interrupt);
    ++ec_irq_rearms;
    if(!ec_irq_reported){ec_irq_reported=true;POWER_DETAIL(print((char*)"EC events: level SCI IRQ9 delivery armed"));}
}
static uint32_t failed_address=0,failed_status=0;
static bool ec_healthy(){for(unsigned i=0;i<ec_count;++i)if(ecs[i].failed)return false;return true;}
static uacpi_namespace_node* nodes[battery::max_packs]{};
static unsigned node_count=0;
static battery::InfoCache information[battery::max_packs]{};
static uint64_t info_reads=0,ec_transactions=0,ec_wait_sleeps=0,last_sample_ms=0,last_sample_cpu_us=0;
enum SamplePhase { SampleAcBefore,SamplePresence,SampleInformation,SampleStatus,SampleAcAfter,SamplePhaseCount };
static uint64_t sample_phase_cpu_us[SamplePhaseCount]{};
static uint64_t worker_cpu_cycles(){
    TtyIrqGuard guard;scheduler_account_cpu(scheduler_cycles());return g_current_task->cpu_cycles;
}
struct UpdateCpu {
    uint64_t tick=0,total=0,events=0,read=0,report=0,publish=0,ui=0,tail=0;
};
static UpdateCpu last_update_cpu{},peak_update_cpu{};
static uint64_t report_format_cycles=0,max_worker_loop_cpu_us=0,max_worker_events_cpu_us=0;
template<class Operation> static auto sample_phase(SamplePhase phase,Operation operation){
    auto cpu=[](){TtyIrqGuard guard;scheduler_account_cpu(scheduler_cycles());return g_current_task->cpu_cycles;};
    uint64_t begin=cpu();
    auto result=operation();
    sample_phase_cpu_us[phase]+=(cpu()-begin)/(tsc_hz/1000000);
    return result;
}
static uacpi_namespace_node* adapters[8]{};
static unsigned adapter_count=0;
static bool ready=false;
static AcpiAllocCache allocation_cache;
static uint64_t runtime_alloc_hits=0,runtime_alloc_fallbacks=0;
static vnode* report_node=nullptr;
static RuntimeReport<8192> published_report;
static uint64_t report_publish_failures=0;
static void attach_report(vnode* point){
    if(point&&published_report.attach(point))report_node=&published_report.node;
}
static void restore_report_mount(){
    if(report_node&&!published_report.restore_mount())
        print((char*)"Battery: runtime report mount could not be restored");
}
static void publish_report(const char* text){
    if(report_node&&!published_report.publish(text,strlen(text)))++report_publish_failures;
}
static char report_text[8192];
struct AdapterState {bool known,connected;};
static AdapterState previous_adapter{};
static AdapterState adapter_state(){
    AdapterState result{ec_healthy()&&adapter_count!=0,false};
    for(unsigned i=0;i<adapter_count&&ec_healthy();++i){
        uacpi_u64 value=0;
        if(uacpi_eval_simple_integer(adapters[i],"_PSR",&value)!=UACPI_STATUS_OK||value>1)result.known=false;
        else result.connected|=value;
    }
    if(result.connected)result.known=true;
    return result;
}
static void report_number(const char* name,uint64_t value){
    resources::append(report_text,sizeof(report_text),name);char number[32];to_str(value,number);
    resources::append(report_text,sizeof(report_text),number);resources::append(report_text,sizeof(report_text),"\n");
}
static void report_update_cpu(const char* prefix,const UpdateCpu& update){
    const char* fields[]={"tick_ms=","cpu_us=","events_cpu_us=","read_cpu_us=",
        "report_cpu_us=","publish_cpu_us=","ui_cpu_us=","tail_cpu_us=","other_cpu_us="};
    uint64_t known=update.events+update.read+update.report+update.publish+update.ui+update.tail;
    const uint64_t values[]={update.tick,update.total,update.events,update.read,update.report,
        update.publish,update.ui,update.tail,update.total>=known?update.total-known:0};
    for(unsigned i=0;i<sizeof(values)/sizeof(values[0]);++i){
        char label[80];resources::copy(label,sizeof(label),prefix);
        resources::append(label,sizeof(label),fields[i]);report_number(label,values[i]);
    }
}
struct EcOwnership {
    EcOwnership(){
        for(;;){
            {TtyIrqGuard guard;if(!thinkpad_audio::busy){thinkpad_audio::busy=true;break;}}
            sleep_ms(1);
        }
    }
    ~EcOwnership(){TtyIrqGuard guard;thinkpad_audio::busy=false;}
};
static uint64_t clock_ns(){
    // The boot timer already calibrated this. CPUID in every clock read made
    // tight EC waits disproportionately expensive, especially under emulation.
    uint64_t hz=tsc_hz,ticks=_usb_rdtsc();
    return (ticks/hz)*1000000000ULL+(ticks%hz)*1000000000ULL/hz;
}
static uacpi_status ec_region(uacpi_region_op op,void* opaque){
    if(op==UACPI_REGION_OP_ATTACH){
        auto* data=(uacpi_region_attach_data*)opaque;
        if(data->generic_info.base>255||data->generic_info.length>256-data->generic_info.base)return UACPI_STATUS_INVALID_ARGUMENT;
        data->out_region_context=data->handler_context;return UACPI_STATUS_OK;
    }
    if(op==UACPI_REGION_OP_DETACH)return UACPI_STATUS_OK;
    if(op!=UACPI_REGION_OP_READ&&op!=UACPI_REGION_OP_WRITE)return UACPI_STATUS_UNIMPLEMENTED;
    auto* rw=(uacpi_region_rw_data*)opaque;auto* ec=(Ec*)rw->region_context;
    if(!ec||!rw->byte_width||rw->byte_width>8||rw->address>256-rw->byte_width)return UACPI_STATUS_INVALID_ARGUMENT;
    if(ec->failed)return UACPI_STATUS_HARDWARE_TIMEOUT;
    // EcOwnership serializes complete AML evaluations with E470 audio/hotkeys.
    // A locked AML field may already own _GL; the public native-lock API is
    // not recursive, so acquire only when the AML thread doesn't own it.
    uacpi_u32 sequence=0;
    bool owned=wyzar_acpi_owns_global_lock();
    uacpi_status status=owned?UACPI_STATUS_OK:uacpi_acquire_global_lock(50,&sequence);
    if(status==UACPI_STATUS_OK){
        auto input=[](uint16_t port){return thinkpad_audio::ec_input(port);};
        auto output=[](uint16_t port,uint8_t value){outb(port,value);};
        auto wait=[&](auto read,unsigned mask,unsigned expected){
            return battery_ec_wait(read,mask,expected,clock_ns,
                [](){asm volatile("pause");},[](){++ec_wait_sleeps;sleep_ms(1);});
        };
        ThinkpadEcProtocol<decltype(input),decltype(output),decltype(wait)> protocol{ec->data,ec->control,input,output,wait};
        uint64_t value=0;
        for(unsigned i=0;i<rw->byte_width;++i){
            ++ec_transactions;
            uint8_t byte=0;bool ok=op==UACPI_REGION_OP_READ?protocol.read(rw->address+i,byte):protocol.write(rw->address+i,uint8_t(rw->value>>(i*8)));
            if(!ok){
                ec->failed=true;failed_address=rw->address+i;failed_status=thinkpad_audio::ec_input(ec->control);
                print((char*)"Battery: EC transaction timed out; further battery firmware polling disabled this boot");
                status=UACPI_STATUS_HARDWARE_TIMEOUT;break;
            }
            value|=uint64_t(byte)<<(i*8);
        }
        if(op==UACPI_REGION_OP_READ)rw->value=value;
        if(!owned)uacpi_release_global_lock(sequence);
    }
    return status;
}
static uacpi_iteration_decision ec_resource(void* context,uacpi_resource* resource){
    auto* ec=(Ec*)context;unsigned port=0;
    if(resource->type==UACPI_RESOURCE_TYPE_IO){
        if(resource->io.minimum!=resource->io.maximum||resource->io.length!=1)return UACPI_ITERATION_DECISION_CONTINUE;
        port=resource->io.minimum;
    }else if(resource->type==UACPI_RESOURCE_TYPE_FIXED_IO&&resource->fixed_io.length==1)port=resource->fixed_io.address;
    if(port&&port!=0x60&&port!=0x64){if(!ec->data)ec->data=port;else if(!ec->control)ec->control=port;}
    return UACPI_ITERATION_DECISION_CONTINUE;
}
static uacpi_iteration_decision discover_ec(void*,uacpi_namespace_node* node,uacpi_u32){
    if(ec_count==4)return UACPI_ITERATION_DECISION_BREAK;
    Ec& ec=ecs[ec_count];ec.node=node;
    if(uacpi_for_each_device_resource(node,"_CRS",ec_resource,&ec)!=UACPI_STATUS_OK||!ec.data||!ec.control||ec.data==ec.control){ec={};return UACPI_ITERATION_DECISION_CONTINUE;}
    if(uacpi_install_address_space_handler(node,UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER,ec_region,&ec)==UACPI_STATUS_OK){
        ++ec_count;
        uacpi_reg_all_opregions(node,UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER);
    }
    return UACPI_ITERATION_DECISION_CONTINUE;
}
static uacpi_iteration_decision discover_power(void*,uacpi_namespace_node* node,uacpi_u32){
    const char* batteries[]={"PNP0C0A",nullptr};const char* ac[]={"ACPI0003",nullptr};
    // Do not filter by _STA: an empty removable slot must remain discoverable.
    if(uacpi_device_matches_pnp_id(node,batteries)&&node_count<battery::max_packs)nodes[node_count++]=node;
    if(uacpi_device_matches_pnp_id(node,ac)&&adapter_count<8)adapters[adapter_count++]=node;
    return UACPI_ITERATION_DECISION_CONTINUE;
}
static bool package(uacpi_namespace_node* node,const char* method,uint32_t* values,unsigned count){
    if(!ec_healthy())return false;
    uacpi_object* object=nullptr;
    if(uacpi_eval_simple_package(node,method,&object)!=UACPI_STATUS_OK)return false;
    uacpi_object_array array{};bool valid=uacpi_object_get_package(object,&array)==UACPI_STATUS_OK&&array.count>=count;
    for(unsigned i=0;valid&&i<count;++i){
        uacpi_u64 value=0;valid=uacpi_object_get_integer(array.objects[i],&value)==UACPI_STATUS_OK&&value<=UINT32_MAX;
        if(valid)values[i]=value;
    }
    uacpi_object_unref(object);return valid;
}
static uint32_t hkey_masks[3]{};
static bool hkey_saved=false,hkey_enabled=false;
static uint64_t ec_worker_entries=0,ec_worker_owned=0,ec_poll_count=0;
static uint64_t ec_query_count=0,ec_query_lock_misses=0,ec_query_deferred=0;
static uint64_t ec_sci_polls=0;
static uint8_t ec_last_polled_status=0;
static uint64_t wake_monitor_start=0,wake_monitor_next=0;
static unsigned wake_monitor_sample=0;
static void start_wake_monitor(){
    if(!POWER_DIAGNOSTICS)return;
    wake_monitor_start=g_tick_count;
    wake_monitor_next=g_tick_count+1000;
    wake_monitor_sample=0;
}
// Called by the USB/main task, independently of the EC worker. Status-only
// reads preserve pending EC/GPE events and never start a transaction.
static void poll_wake_monitor(){
    if(!POWER_DIAGNOSTICS)return;
    if(!wake_monitor_next||g_tick_count<wake_monitor_next)return;
    TtyIrqGuard guard;
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: elapsed ms",g_tick_count-wake_monitor_start));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: worker entries",ec_worker_entries));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: worker lock acquired",ec_worker_owned));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: poll count",ec_poll_count));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: SCI IRQ count",ec_delivery.interrupts));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: native EC GPE count",ec_gpe_interrupts));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: SCI delivery installed/suspended/pending",
        unsigned(ec_delivery.installed)|(unsigned(ec_delivery.suspended)<<1)|(unsigned(ec_delivery.pending)<<2)));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: SCI PIC mask",inb(PIC2_DATA)&2));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: query count",ec_query_count));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: pending SCI",thinkpad_audio::ec_events.pending));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: SCI observations across all readers",thinkpad_audio::ec_events.observations));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: latched queries",thinkpad_audio::ec_events.latched_queries));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: polls observing SCI_EVT",ec_sci_polls));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: last polled EC status",ec_last_polled_status));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: Global Lock misses",ec_query_lock_misses));
    POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: deferred IBF/OBF",ec_query_deferred));
    thinkpad_audio::log_hex("Wake EC monitor: supported/ready/failed/busy",
        unsigned(thinkpad_audio::supported)|(unsigned(thinkpad_audio::hotkey_mode_ready)<<1)|
        (unsigned(thinkpad_audio::failed)<<2)|(unsigned(thinkpad_audio::busy)<<3));
    for(unsigned i=0;i<ec_count;++i){
        print((char*)(ecs[i].failed?"Wake EC monitor: EC driver status FAILED":"Wake EC monitor: EC driver status healthy"));
        POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: EC status",thinkpad_audio::ec_input(ecs[i].control)));
    }
    acpi_fadt* fadt=nullptr;
    if(uacpi_table_fadt(&fadt)==UACPI_STATUS_OK&&fadt&&
       fadt->gpe0_blk==0x1880&&fadt->gpe0_blk_len==32){
        POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: EC GPE status bank",
            inb(0x1884)));
        POWER_DETAIL(thinkpad_audio::log_hex("Wake EC monitor: EC GPE enable bank",
            inb(0x1894)));
    }
    const unsigned offsets[]={1000,5000,15000,30000};
    ++wake_monitor_sample;
    wake_monitor_next=wake_monitor_sample<4?wake_monitor_start+offsets[wake_monitor_sample]:0;
}
// All calls run under EcOwnership, including the boot initialization caller.
static bool hkey_integer(const char* method,uint64_t argument,uacpi_u64& result){
    auto* value=uacpi_object_create_integer(argument);
    if(!value)return false;
    uacpi_object_array args{&value,1};
    auto status=uacpi_eval_integer(uacpi_namespace_root(),method,&args,&result);
    uacpi_object_unref(value);
    if(status!=UACPI_STATUS_OK)thinkpad_audio::log_hex("HKEY: evaluation failed",status);
    return status==UACPI_STATUS_OK;
}
static bool configure_hkey(){
    POWER_DETAIL(print((char*)"HKEY: setup begin (revision 3)"));
    if(!thinkpad_audio::hotkey_firmware()){
        print((char*)"HKEY: firmware profile check failed");
        return false;
    }
    uacpi_u64 version=0;
    auto version_status=uacpi_eval_simple_integer(uacpi_namespace_root(),
        "\\_SB.PCI0.LPC.EC.HKEY.MHKV",&version);
    POWER_DETAIL(thinkpad_audio::log_hex("HKEY: MHKV evaluation status",version_status));
    POWER_DETAIL(thinkpad_audio::log_hex("HKEY: MHKV interface version",version));
    if(version_status!=UACPI_STATUS_OK||version!=0x200){
        print((char*)"HKEY: interface version check failed");return false;
    }
    uint32_t supported[3]{};
    uint32_t active[3]{};
    for(unsigned bank=0;bank<3;++bank){
        uacpi_u64 mask=0;
        if(!hkey_integer("\\_SB.PCI0.LPC.EC.HKEY.MHKA",bank+1,mask)||mask>UINT32_MAX)return false;
        supported[bank]=mask;
        if(!hkey_integer("\\_SB.PCI0.LPC.EC.HKEY.MHKN",bank+1,mask)||mask>UINT32_MAX)return false;
        active[bank]=mask;
        if(hkey_saved&&(hkey_masks[bank]&~supported[bank])){
            print((char*)"HKEY: saved mask contains unsupported events");return false;
        }
    }
    if(!hkey_saved){
        for(unsigned bank=0;bank<3;++bank)hkey_masks[bank]=active[bank]&supported[bank];
        hkey_saved=true;
    }
    bool ok=true;
    for(unsigned bank=0;bank<3&&ok;++bank){
        POWER_DETAIL(thinkpad_audio::log_hex("HKEY: supported mask",supported[bank]));
        POWER_DETAIL(thinkpad_audio::log_hex("HKEY: requested mask",hkey_masks[bank]));
        for(unsigned bit=0;bit<32&&ok;++bit){
            if(!(supported[bank]&(1u<<bit)))continue;
            uacpi_object* values[]={uacpi_object_create_integer(bank*32+bit+1),
                uacpi_object_create_integer((hkey_masks[bank]>>bit)&1)};
            if(values[0]&&values[1]){
                uacpi_object_array args{values,2};
                ok=uacpi_execute(uacpi_namespace_root(),"\\_SB.PCI0.LPC.EC.HKEY.MHKM",&args)==UACPI_STATUS_OK;
            }else ok=false;
            for(auto* value:values)if(value)uacpi_object_unref(value);
        }
        uacpi_u64 actual=0;
        ok=ok&&hkey_integer("\\_SB.PCI0.LPC.EC.HKEY.MHKN",bank+1,actual);
        if(ok){
            POWER_DETAIL(thinkpad_audio::log_hex("HKEY: mask readback",actual));
            ok=(actual&supported[bank])==hkey_masks[bank];
        }
    }
    auto* enabled=uacpi_object_create_integer(ok?1:0);
    if(!enabled)return false;
    uacpi_object_array args{&enabled,1};
    auto status=uacpi_execute(uacpi_namespace_root(),"\\_SB.PCI0.LPC.EC.HKEY.MHKC",&args);
    uacpi_object_unref(enabled);
    uacpi_u64 readback=0;
    hkey_enabled=ok&&status==UACPI_STATUS_OK&&
        uacpi_eval_simple_integer(uacpi_namespace_root(),"\\_SB.PCI0.LPC.EC.HKEY.DHKC",&readback)==UACPI_STATUS_OK&&readback==1;
    thinkpad_audio::log_result(hkey_enabled,"HKEY: enabled with verified event masks","HKEY: enable/mask setup failed");
    return hkey_enabled;
}
static void drain_hkey(){
    if(!hkey_enabled)return;
    ++hkey_polls;
    for(unsigned i=0;i<16;++i){
        uacpi_u64 event=0;
        if(uacpi_eval_simple_integer(uacpi_namespace_root(),
            "\\_SB.PCI0.LPC.EC.HKEY.MHKP",&event)!=UACPI_STATUS_OK){
            hkey_enabled=false;print((char*)"HKEY: event read failed");return;
        }
        if(!event)return;
        POWER_DETAIL(thinkpad_audio::log_hex("HKEY: event",event));
        if(event==0x6060){
            uacpi_u64 state=0;
            if(uacpi_eval_simple_integer(uacpi_namespace_root(),
                "\\_SB.PCI0.LPC.EC.HKEY.GMKS",&state)==UACPI_STATUS_OK)
                POWER_DETAIL(thinkpad_audio::log_hex("HKEY: FnLock state",state));
        }
    }
}
static void initialize(){
    POWER_DETAIL(print((char*)"E470 HKEY test build: revision 3 (native AML arguments)"));
    EcOwnership ownership;
    uacpi_context_set_log_level(UACPI_LOG_WARN);
    uacpi_context_set_loop_timeout(2);
    uacpi_status status=uacpi_initialize(UACPI_FLAG_NO_ACPI_MODE|UACPI_FLAG_BAD_CSUM_FATAL);
    if(status==UACPI_STATUS_OK)status=uacpi_namespace_load();
    if(status!=UACPI_STATUS_OK){print((char*)"Battery: ACPI namespace unavailable");print((char*)uacpi_status_to_string(status));return;}
    if(uacpi_enter_acpi_mode()!=UACPI_STATUS_OK)print((char*)"Battery: ACPI mode transition failed; readings may be unavailable");
    uacpi_find_devices("PNP0C09",discover_ec,nullptr);
    // The E470's _SB._INI establishes OSIF/H8DR before device and wake AML.
    // EC handlers must already exist because initialization reads EC fields.
    if(thinkpad_audio::hotkey_firmware()){
        status=uacpi_namespace_initialize();
        if(status!=UACPI_STATUS_OK){
            print((char*)"Battery: ACPI namespace initialization failed");
            print((char*)uacpi_status_to_string(status));return;
        }
        POWER_DETAIL(
        const char* paths[]={"\\OSIF","\\H8DR","\\LNUX"};
        for(const char* path:paths){
            uacpi_u64 value=0;
            if(uacpi_eval_simple_integer(uacpi_namespace_root(),path,&value)==UACPI_STATUS_OK)
                POWER_DETAIL(thinkpad_audio::log_hex(path,value));
        }
        );
        configure_hkey();
        install_ec_events();
    }
    uacpi_namespace_for_each_child(uacpi_namespace_root(),discover_power,nullptr,UACPI_OBJECT_DEVICE_BIT,UACPI_MAX_DEPTH_ANY,nullptr);
    install_power_button();
    ready=true;
    char count[24];to_str(node_count,count);print((char*)"Battery: ACPI system-battery slots detected:");print(count);
}
static battery::Snapshot sample(){
    uint64_t started=g_tick_count;
    uint64_t cpu_started;
    {TtyIrqGuard guard;scheduler_account_cpu(scheduler_cycles());cpu_started=g_current_task->cpu_cycles;}
    battery::Pack packs[battery::max_packs]{};
    uint32_t voltages[battery::max_packs];
    for(unsigned i=0;i<battery::max_packs;++i)voltages[i]=battery::unknown;
    for(auto& phase:sample_phase_cpu_us)phase=0;
    auto before=sample_phase(SampleAcBefore,[](){return adapter_state();});
    if(previous_adapter.known&&before.known&&previous_adapter.connected!=before.connected)
        for(unsigned i=0;i<node_count;++i)information[i].next=0;
    for(unsigned i=0;i<node_count;++i){
        auto& p=packs[i];p.detected=true;uacpi_u32 sta=0;
        if(!ec_healthy())continue;
        if(sample_phase(SamplePresence,[&](){return uacpi_eval_sta(nodes[i],&sta);})!=UACPI_STATUS_OK)continue;
        p.presence_known=true;p.present=(sta&0x11)==0x11;
        auto& cached=information[i];
        if(!p.present){cached.absent();continue;}
        uint32_t info[9],state[4];
        if(cached.due(g_tick_count)){
            ++info_reads;
            sample_phase(SampleInformation,[&](){
                if(package(nodes[i],"_BIX",info,9)&&info[0]<=1)cached.store(g_tick_count,true,info[1],info[3],info[5]);
                else if(package(nodes[i],"_BIF",info,9))cached.store(g_tick_count,true,info[0],info[2],info[4]);
                else cached.store(g_tick_count,false);
                return cached.valid;
            });
        }
        if(cached.valid){p.units=cached.units;p.full=cached.full;p.voltage=cached.voltage;}
        if(sample_phase(SampleStatus,[&](){return package(nodes[i],"_BST",state,4);})){
            p.state=state[0];p.rate=state[1];p.remaining=state[2];voltages[i]=state[3];
        }
    }
    auto after=sample_phase(SampleAcAfter,[](){return adapter_state();});
    previous_adapter=after;
    auto s=battery::summarize(packs,node_count,after.known,after.connected);
    bool transition=before.known&&after.known&&before.connected!=after.connected;
    if(transition){
        // An unplug/plug during EC reads isn't a coherent state observation.
        s.status_known=false;s.charging=false;s.discharging=false;s.minutes=-1;s.percent=-1;
        for(unsigned i=0;i<node_count;++i)information[i].next=0;
    }
    if(!ec_healthy()){
        s={};s.detected=node_count;
        for(unsigned i=0;i<node_count;++i)packs[i].presence_known=false;
    }
    last_sample_ms=g_tick_count-started;
    uint64_t format_started=worker_cpu_cycles();
    last_sample_cpu_us=(format_started-cpu_started)/(tsc_hz/1000000);
    resources::copy(report_text,sizeof(report_text),"Wyzar battery report v1\nbackend=ACPI control-method (polling)\n");
    report_number("sample_tick_ms=",g_tick_count);report_number("battery_slots=",node_count);report_number("embedded_controllers=",ec_count);
    report_number("sample_elapsed_ms=",last_sample_ms);report_number("info_reads_total=",info_reads);report_number("ec_transactions_total=",ec_transactions);
    report_number("sample_cpu_us=",last_sample_cpu_us);
    report_number("sample_ac_before_cpu_us=",sample_phase_cpu_us[SampleAcBefore]);
    report_number("sample_presence_cpu_us=",sample_phase_cpu_us[SamplePresence]);
    report_number("sample_information_cpu_us=",sample_phase_cpu_us[SampleInformation]);
    report_number("sample_status_cpu_us=",sample_phase_cpu_us[SampleStatus]);
    report_number("sample_ac_after_cpu_us=",sample_phase_cpu_us[SampleAcAfter]);
    report_number("aml_runtime_alloc_hits_total=",runtime_alloc_hits);
    report_number("aml_runtime_alloc_fallbacks_total=",runtime_alloc_fallbacks);
    report_number("report_publish_failures_total=",report_publish_failures);
    // Full publication time is only known after the write. Report the last
    // completed update and the peak update, with their own sample timestamps,
    // instead of attributing old publication time to the current firmware read.
    report_update_cpu("last_update_",last_update_cpu);
    report_update_cpu("peak_update_",peak_update_cpu);
    report_number("max_worker_loop_cpu_us=",max_worker_loop_cpu_us);
    report_number("max_worker_events_cpu_us=",max_worker_events_cpu_us);
    report_number("ec_wait_sleeps_total=",ec_wait_sleeps);
    report_number("worker_loops_total=",worker_loops);
    report_number("worker_cpu_us_total=",worker_cpu_us);
    report_number("hkey_polls_total=",hkey_polls);
    report_number("sci_dispatches_total=",sci_dispatches);
    report_number("ec_irq_rearms_total=",ec_irq_rearms);
    report_number("ec_irq_idle_skips_total=",ec_irq_idle_skips);
    report_number("max_ec_event_cpu_us=",max_event_cpu_us);
    report_number("max_ec_event_elapsed_ms=",max_event_elapsed_ms);
    report_number("ec_failed=",!ec_healthy());
    if(!ec_healthy()){report_number("failed_ec_address=",failed_address);report_number("failed_ec_status=",failed_status);}
    report_number("ac_known=",s.ac_known);report_number("ac_connected=",s.ac);
    report_number("ac_before_known=",before.known);report_number("ac_before_connected=",before.connected);
    report_number("ac_after_known=",after.known);report_number("ac_after_connected=",after.connected);report_number("ac_transition_during_sample=",transition);
    report_number("interpreted_status_known=",s.status_known);report_number("interpreted_charging=",s.charging);report_number("interpreted_discharging=",s.discharging);
    report_number("present_packs=",s.present);
    if(s.percent>=0)report_number("percent=",s.percent);else resources::append(report_text,sizeof(report_text),"percent=unavailable\n");
    for(unsigned i=0;i<node_count;++i){
        report_number("pack_index=",i);report_number("presence_known=",packs[i].presence_known);report_number("present=",packs[i].present);
        report_number("units=",packs[i].units);report_number("last_full_capacity=",packs[i].full);
        report_number("remaining_capacity=",packs[i].remaining);report_number("present_rate=",packs[i].rate);report_number("state_bits=",packs[i].state);
        report_number("design_voltage_mv=",packs[i].voltage);report_number("present_voltage_mv=",voltages[i]);
    }
    report_format_cycles=worker_cpu_cycles()-format_started;
    return s;
}
// Run on the AML worker under EcOwnership. QR_EC consumes an event, so
// hand each nonzero reply to the same EC's firmware method after unlocking.
static bool e470_events_ready(){
    return thinkpad_audio::supported&&thinkpad_audio::hotkey_mode_ready&&!thinkpad_audio::failed;
}
static bool service_e470_query(){
    ++ec_poll_count;
    if(!e470_events_ready())return false;
    for(unsigned i=0;i<ec_count;++i){
        Ec& ec=ecs[i];
        if(ec.failed || ec.control!=thinkpad_audio::control_port || ec.data!=thinkpad_audio::data_port)continue;
        {TtyIrqGuard guard;if(g_fn_trace.active(g_tick_count))g_fn_trace.flags|=4;}
        ec_last_polled_status=thinkpad_audio::ec_input(ec.control);
        if(ec_last_polled_status&0x20)++ec_sci_polls;
        if(!thinkpad_audio::ec_events.pending)return false;
        uacpi_u32 sequence=0;
        if(uacpi_acquire_global_lock(50,&sequence)!=UACPI_STATUS_OK){
            ++ec_query_lock_misses;
            TtyIrqGuard guard;g_fn_trace.append(g_tick_count,9,1);return false;
        }
        uint8_t code=0;
        bool issued=false,received=false;
        // A prior status read may have cleared SCI_EVT. A remembered
        // indication still warrants a query once IBF and OBF are idle.
        {
            TtyIrqGuard guard;
            uint8_t controller_status=thinkpad_audio::ec_input(ec.control);
            bool from_latch=!(controller_status&0x20);
            if(thinkpad_audio::ec_events.begin_query(controller_status)){
                if(from_latch)POWER_DETAIL(print((char*)"Hotkeys: querying remembered SCI event"));
                outb(ec.control,0x84);
                issued=true;
            }
        }
        if(issued){
            received=battery_ec_wait([&](){return thinkpad_audio::ec_input(ec.control);},3u,1u,clock_ns,
                [](){asm volatile("pause");},[](){sleep_ms(1);});
            if(received)code=inb(ec.data);
            {TtyIrqGuard guard;thinkpad_audio::ec_events.finish_query();}
        }
        uacpi_release_global_lock(sequence);
        if(!issued){++ec_query_deferred;return false;}
        ++ec_query_count;
        if(!received){
            ec.failed=true;thinkpad_audio::failed=true;
            print((char*)"Hotkeys: EC query timeout; event service disabled this boot");
            TtyIrqGuard guard;g_fn_trace.append(g_tick_count,9,2);return false;
        }
        if(!code){
            // A zero reply means the EC reported no event. Keep one marker
            // per capture even if firmware leaves SCI_EVT asserted.
            TtyIrqGuard guard;
            if(g_fn_trace.active(g_tick_count)){
                if(!(g_fn_trace.flags&8))g_fn_trace.append(g_tick_count,8,0);
                g_fn_trace.flags|=8;
            }
            return false;
        }
        {TtyIrqGuard guard;g_fn_trace.append(g_tick_count,8,code);}
        POWER_DETAIL(thinkpad_audio::log_hex("EC: firmware event",code));
        if(code==0x7b)POWER_DETAIL(print((char*)"EC event 0x7B: CPU performance capabilities changed"));
        if(code==0x26)POWER_DETAIL(print((char*)"EC event 0x26: AC-connected firmware notification"));
        if(code==0x27)POWER_DETAIL(print((char*)"EC event 0x27: AC-disconnected firmware notification"));
        if(code==0x88)POWER_DETAIL(print((char*)"EC event 0x88: discrete-GPU firmware notification"));
        constexpr char hex[]="0123456789ABCDEF";
        char method[]={'_','Q',hex[code>>4],hex[code&15],0};
        uint64_t event_started=g_tick_count,event_cpu;
        {TtyIrqGuard guard;scheduler_account_cpu(scheduler_cycles());event_cpu=g_current_task->cpu_cycles;}
        auto status=uacpi_execute_simple(ec.node,method);
        // Lenovo's Fn+Esc event requires a media-key state read to finish
        // updating its status, as in the Linux thinkpad-acpi HKEY handler.
        if(status==UACPI_STATUS_OK&&code==0x74){
            uacpi_u64 state=0;
            status=uacpi_eval_simple_integer(ec.node,"HKEY.GMKS",&state);
            if(status==UACPI_STATUS_OK)POWER_DETAIL(thinkpad_audio::log_hex("Hotkeys: FnLock event GMKS",state));
        }
        uint64_t event_us;
        {TtyIrqGuard guard;scheduler_account_cpu(scheduler_cycles());
         event_us=(g_current_task->cpu_cycles-event_cpu)/(tsc_hz/1000000);}
        uint64_t elapsed=g_tick_count-event_started;
        if(event_us>max_event_cpu_us)max_event_cpu_us=event_us;
        if(elapsed>max_event_elapsed_ms)max_event_elapsed_ms=elapsed;
        if(event_us>=5000){
            POWER_DETAIL(thinkpad_audio::log_hex("EC: CPU-heavy firmware event",code));
            POWER_DETAIL(thinkpad_audio::log_hex("EC: firmware event CPU microseconds",event_us));
            POWER_DETAIL(thinkpad_audio::log_hex("EC: firmware event elapsed milliseconds",elapsed));
        }
        if(status!=UACPI_STATUS_OK){
            thinkpad_audio::log_hex("Hotkeys: EC event AML status",status);
            TtyIrqGuard guard;g_fn_trace.append(g_tick_count,10,status);
        }
        return true;
    }
    return false;
}
static void drain_resume_ec_queries(){
    // Query only indications actually observed by an EC status reader.
    // Bound the drain and execute each firmware _Qxx.
    unsigned count=0;
    while(count<16&&service_e470_query()){
        ++count;
        drain_hkey();
    }
    POWER_DETAIL(thinkpad_audio::log_hex("Hotkeys: resume EC events drained",count));
}
static void resume_ec_events(){
    if(!ec_delivery.installed)return;
    // FreeBSD D60131 reports the same readable-but-event-silent Lenovo EC
    // state after S3. Run the standard burst handshake while still polled
    // and before enabling GPE/IRQ delivery, under both EC ownership and _GL.
    auto masked=uacpi_suspend_gpe(nullptr,0x20);
    POWER_DETAIL(thinkpad_audio::log_hex("EC rearm: GPE suspend status",masked));
    if(masked!=UACPI_STATUS_OK){thinkpad_audio::log_hex("EC rearm: GPE suspend failed",masked);return;}
    uacpi_u32 sequence=0;
    auto locked=uacpi_acquire_global_lock(50,&sequence);
    POWER_DETAIL(thinkpad_audio::log_hex("EC rearm: Global Lock status",locked));
    if(locked!=UACPI_STATUS_OK)thinkpad_audio::log_hex("EC rearm: Global Lock failed",locked);
    if(locked==UACPI_STATUS_OK){
        auto input=[](uint16_t port){return thinkpad_audio::ec_input(port);};
        auto output=[](uint16_t port,uint8_t value){outb(port,value);};
        auto wait=[](auto read,unsigned mask,unsigned expected){
            uint64_t started=clock_ns();
            for(;;){
                if((read()&mask)==expected)return true;
                if(clock_ns()-started>=20000000)return false;
                asm volatile("pause");
            }
        };
        ThinkpadEcProtocol<decltype(input),decltype(output),decltype(wait)> protocol{
            interrupt_ec->data,interrupt_ec->control,input,output,wait};
        auto result=protocol.rearm_events();
        uacpi_release_global_lock(sequence);
        POWER_DETAIL(thinkpad_audio::log_hex("EC rearm: initial status",result.initial));
        POWER_DETAIL(thinkpad_audio::log_hex("EC rearm: burst acknowledge",result.acknowledgement));
        POWER_DETAIL(thinkpad_audio::log_hex("EC rearm: final status",result.final_status));
        POWER_DETAIL(thinkpad_audio::log_hex("EC rearm: enable/ack/disable/idle",
            unsigned(result.enable_sent)|(unsigned(result.ack_received)<<1)|
            (unsigned(result.disable_sent)<<2)|(unsigned(result.exited)<<3)));
        thinkpad_audio::log_result(result.success(),"EC rearm: burst handshake verified",
                                  "EC rearm: burst handshake not verified");
        if(result.enable_sent&&!result.exited){
            interrupt_ec->failed=true;thinkpad_audio::failed=true;
            print((char*)"EC rearm: incomplete command state; EC backend remains disabled");
            return;
        }
    }
    auto status=uacpi_resume_gpe(nullptr,0x20);
    POWER_DETAIL(thinkpad_audio::log_hex("EC events: resume GPE status",status));
    if(status!=UACPI_STATUS_OK){thinkpad_audio::log_hex("EC events: GPE resume failed",status);return;}
    {TtyIrqGuard guard;ec_delivery.resume();}
    // Raw GPE users must explicitly check pending state after rearming.
    thinkpad_audio::ec_input(interrupt_ec->control);
    dispatch();drain();drain_resume_ec_queries();
    finish_ec_events(e470_events_ready()&&ec_healthy());
    POWER_DETAIL(
        uacpi_event_info info{};
        if(uacpi_gpe_info(nullptr,0x20,&info)==UACPI_STATUS_OK)
            thinkpad_audio::log_hex("EC events: resumed GPE info",info);
    );
    POWER_DETAIL(print((char*)"EC events: S3 event delivery resumed"));
}
static void service(){
    if(!ready){
        const char* message="Wyzar battery report v1\nbackend=unavailable (see /run/boot.log)\n";
        publish_report(message);
        task_exit();return;
    }
    battery::Warning warnings{};battery::Snapshot previous{};unsigned steady=0;
    uint64_t next=0;
    AcpiRuntimePoll polls;
    for(;;){
        uint64_t cpu_started;
        {TtyIrqGuard guard;scheduler_account_cpu(scheduler_cycles());cpu_started=g_current_task->cpu_cycles;}
        ++ec_worker_entries;
        {EcOwnership ownership;++ec_worker_owned;
         if(polls.dispatch(g_tick_count,ec_delivery.pending)){++sci_dispatches;dispatch();}
         drain();
         bool query=service_e470_query();
         if(polls.hkey(g_tick_count,query))drain_hkey();}
        uint64_t events_end=worker_cpu_cycles(),tail_start=events_end;
        uint64_t divisor=tsc_hz/1000000;
        uint64_t events_us=(events_end-cpu_started)/divisor;
        if(events_us>max_worker_events_cpu_us)max_worker_events_cpu_us=events_us;
        bool sampled=g_tick_count>=next;
        UpdateCpu update{};
        if(sampled){
            update.events=events_us;
            uint64_t read_start=worker_cpu_cycles();
            battery::Snapshot s;
            {EcOwnership ownership;s=sample();}
            uint64_t read_end=worker_cpu_cycles();
            update.tick=g_tick_count;
            update.report=report_format_cycles/divisor;
            update.read=(read_end-read_start-report_format_cycles)/divisor;
            next=g_tick_count+5000; // A slow firmware call must not trigger back-to-back polls.
            // Require three consecutive comparable rate estimates before displaying time.
            if(s.minutes>=0&&previous.minutes>=0&&s.minutes>=previous.minutes-3&&s.minutes<=previous.minutes+3)++steady;else steady=0;
            previous=s;if(steady<2)s.minutes=-1;
            // RAM-only diagnostic file survives system-root switches and never
            // wakes a USB disk. Publish only from the BSP service task.
            uint64_t publish_start=worker_cpu_cycles();
            publish_report(report_text);
            uint64_t publish_end=worker_cpu_cycles();
            update.publish=(publish_end-publish_start)/divisor;
            unsigned warning=warnings.update(s);
            {TtyIrqGuard guard;
             if(!battery::equal(battery::value,s)||battery::warning!=warnings.level){
                 battery::value=s;battery::warning=warnings.level;++battery::revision;}
             if(warning){battery::alert=warning;++battery::revision;}}
            tail_start=worker_cpu_cycles();
            update.ui=(tail_start-publish_end)/divisor;
        }
        finish_ec_events(e470_events_ready()&&ec_healthy());
        bool pressed;
        {TtyIrqGuard guard;pressed=power_button_pending;power_button_pending=false;}
        if(pressed){
            bool queued=power_button_action&&power_button_action();
            print((char*)(queued?"Power: button requested Sleep":
                                "Power: button ignored; Sleep unavailable"));
        }
        uint64_t loop_end=worker_cpu_cycles();
        uint64_t loop_us=(loop_end-cpu_started)/divisor;
        worker_cpu_us+=loop_us;++worker_loops;
        if(loop_us>max_worker_loop_cpu_us)max_worker_loop_cpu_us=loop_us;
        if(sampled){
            update.total=loop_us;update.tail=(loop_end-tail_start)/divisor;
            last_update_cpu=update;
            if(update.total>peak_update_cpu.total)peak_update_cpu=update;
        }
        sleep_ms(e470_events_ready()?20:250);
    }
}
}

extern "C" {
uacpi_status uacpi_kernel_get_rsdp(uacpi_phys_addr* out){
    if(!rsdp_req.response||!rsdp_req.response->address)return UACPI_STATUS_NOT_FOUND;
    uint64_t address=(uint64_t)rsdp_req.response->address;*out=address>=HHDM?address-HHDM:address;return UACPI_STATUS_OK;
}
void* uacpi_kernel_map(uacpi_phys_addr address,uacpi_size length){
    if(!length||address>=0x1000000000000ULL||length>0x1000000||length>0x1000000000000ULL-address)return UACPI_MAP_FAILED;
    TtyIrqGuard guard;
    for(uint64_t p=address&~4095ULL;p<address+length;p+=4096){
        bool ram=false;
        if(memmap_req.response)for(uint64_t i=0;i<memmap_req.response->entry_count;++i){
            const auto* entry=memmap_req.response->entries[i];
            if(p>=entry->base&&p-entry->base<entry->length&&
               (entry->type==LIMINE_MEMMAP_USABLE||entry->type==LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE||
                entry->type==LIMINE_MEMMAP_ACPI_RECLAIMABLE||entry->type==LIMINE_MEMMAP_ACPI_NVS))ram=true;
        }
        // PAT slot 3 remains UC; slot 2 is WC for the framebuffer.
        map_page(HHDM+p,p,WRITABLE|NX|(ram?0:0x18));
    }
    return (void*)(HHDM+address);
}
void uacpi_kernel_unmap(void*,uacpi_size){} // Shared HHDM mappings remain kernel-owned.
void uacpi_kernel_log(uacpi_log_level,const char* message){print((char*)message);}
void* uacpi_kernel_alloc(uacpi_size size){
    if(battery_acpi::ready&&size){
        TtyIrqGuard guard;
        if(void* cached=battery_acpi::allocation_cache.allocate(size)){
            ++battery_acpi::runtime_alloc_hits;return cached;
        }
        ++battery_acpi::runtime_alloc_fallbacks;
    }
    return kmalloc(size);
}
void uacpi_kernel_free(void* p){
    AcpiAllocCache::Release result;
    {TtyIrqGuard guard;result=battery_acpi::allocation_cache.release(p);}
    if(result==AcpiAllocCache::Release::Freed)return;
    if(result==AcpiAllocCache::Release::Invalid){
        print((char*)"ACPI: invalid cached allocation free");hcf();
    }
    kfree(p);
}
uacpi_u64 uacpi_kernel_get_nanoseconds_since_boot(){return battery_acpi::clock_ns();}
void uacpi_kernel_stall(uacpi_u8 us){uint64_t end=battery_acpi::clock_ns()+uint64_t(us)*1000;while(battery_acpi::clock_ns()<end)asm volatile("pause");}
void uacpi_kernel_sleep(uacpi_u64 ms){sleep_ms(ms);}
uacpi_thread_id uacpi_kernel_get_thread_id(){return (uacpi_thread_id)(g_current_task?g_current_task:(Task*)1);}
uacpi_interrupt_state uacpi_kernel_disable_interrupts(){uint64_t flags;asm volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");return flags;}
void uacpi_kernel_restore_interrupts(uacpi_interrupt_state flags){asm volatile("pushq %0; popfq"::"r"(flags):"memory","cc");}
uacpi_handle uacpi_kernel_create_semaphore(uacpi_u32 units){auto* p=(uint32_t*)kmalloc(4);if(p)*p=units;return p;}
void uacpi_kernel_free_semaphore(uacpi_handle p){kfree(p);}
uacpi_status uacpi_kernel_wait_for_semaphore(uacpi_handle p,uacpi_u16 timeout){
    uint64_t begin=g_tick_count;
    do{
        uint32_t old=__atomic_load_n((uint32_t*)p,__ATOMIC_ACQUIRE);
        if(old&&__atomic_compare_exchange_n((uint32_t*)p,&old,old-1,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return UACPI_STATUS_OK;
        if(!timeout||(timeout!=0xffff&&g_tick_count-begin>=timeout))break;
        battery_acpi::dispatch();sleep_ms(1);
    }while(true);return UACPI_STATUS_TIMEOUT;
}
void uacpi_kernel_signal_semaphore(uacpi_handle p){__atomic_fetch_add((uint32_t*)p,1,__ATOMIC_RELEASE);}
uacpi_handle uacpi_kernel_create_spinlock(){auto* p=(uint8_t*)kmalloc(1);if(p)*p=0;return p;}
void uacpi_kernel_free_spinlock(uacpi_handle p){kfree(p);}
uacpi_cpu_flags uacpi_kernel_lock_spinlock(uacpi_handle p){auto flags=uacpi_kernel_disable_interrupts();while(__atomic_test_and_set((uint8_t*)p,__ATOMIC_ACQUIRE))asm volatile("pause");return flags;}
void uacpi_kernel_unlock_spinlock(uacpi_handle p,uacpi_cpu_flags flags){__atomic_clear((uint8_t*)p,__ATOMIC_RELEASE);uacpi_kernel_restore_interrupts(flags);}
uacpi_status uacpi_kernel_handle_firmware_request(uacpi_firmware_request*){return UACPI_STATUS_DENIED;}
uacpi_status uacpi_kernel_install_interrupt_handler(uacpi_u32 irq,uacpi_interrupt_handler handler,uacpi_handle context,uacpi_handle* out){
    TtyIrqGuard guard;
    if(irq>=16||g_irq_handlers[irq]||battery_acpi::sci)return UACPI_STATUS_DENIED;
    unsigned mask=inb(irq<8?PIC1_DATA:PIC2_DATA);if(!(mask&(1u<<(irq%8))))return UACPI_STATUS_DENIED;
    battery_acpi::sci=handler;battery_acpi::sci_context=context;*out=(void*)(uintptr_t)(irq+1);return UACPI_STATUS_OK;
}
uacpi_status uacpi_kernel_uninstall_interrupt_handler(uacpi_interrupt_handler,uacpi_handle){battery_acpi::sci=nullptr;return UACPI_STATUS_OK;}
uacpi_handle uacpi_kernel_create_work_item(){auto* w=(battery_acpi::Work*)kmalloc(sizeof(battery_acpi::Work));if(w)*w={};return w;}
void uacpi_kernel_free_work_item(uacpi_handle p){kfree(p);}
void uacpi_kernel_schedule_work(uacpi_work_type,uacpi_handle item,uacpi_work_handler handler,uacpi_handle context){
    auto* w=(battery_acpi::Work*)item;w->handler=handler;w->context=context;w->next=nullptr;w->pending=true;
    if(battery_acpi::work_tail)battery_acpi::work_tail->next=w;else battery_acpi::work_head=w;battery_acpi::work_tail=w;
}
uacpi_status uacpi_kernel_wait_for_work_completion(){while(battery_acpi::work_head)battery_acpi::drain();return UACPI_STATUS_OK;}
struct BatteryIo {uint16_t base;uint32_t length;};
uacpi_status uacpi_kernel_io_map(uacpi_io_addr base,uacpi_size length,uacpi_handle* out){
    if(!length||base>65535||length>65536-base)return UACPI_STATUS_INVALID_ARGUMENT;
    auto* io=(BatteryIo*)kmalloc(sizeof(BatteryIo));if(!io)return UACPI_STATUS_OUT_OF_MEMORY;
    *io={(uint16_t)base,(uint32_t)length};*out=io;return UACPI_STATUS_OK;
}
void uacpi_kernel_io_unmap(uacpi_handle io){kfree(io);}
#define BATTERY_IO_READ(bits,type,insn) \
uacpi_status uacpi_kernel_io_read##bits(uacpi_handle h,uacpi_size offset,type* out){ \
    auto* io=(BatteryIo*)h;if(offset>io->length||sizeof(type)>io->length-offset)return UACPI_STATUS_INVALID_ARGUMENT; \
    uint16_t port=io->base+offset;asm volatile(insn " %1, %0":"=a"(*out):"Nd"(port):"memory");return UACPI_STATUS_OK;}
#define BATTERY_IO_WRITE(bits,type,insn) \
uacpi_status uacpi_kernel_io_write##bits(uacpi_handle h,uacpi_size offset,type value){ \
    auto* io=(BatteryIo*)h;if(offset>io->length||sizeof(type)>io->length-offset)return UACPI_STATUS_INVALID_ARGUMENT; \
    uint16_t port=io->base+offset;asm volatile(insn " %0, %1"::"a"(value),"Nd"(port):"memory");return UACPI_STATUS_OK;}
BATTERY_IO_READ(8,uacpi_u8,"inb")
BATTERY_IO_READ(16,uacpi_u16,"inw")
BATTERY_IO_READ(32,uacpi_u32,"inl")
BATTERY_IO_WRITE(8,uacpi_u8,"outb")
BATTERY_IO_WRITE(16,uacpi_u16,"outw")
BATTERY_IO_WRITE(32,uacpi_u32,"outl")
#undef BATTERY_IO_READ
#undef BATTERY_IO_WRITE
// PCI mechanism 1 supports segment zero and the conventional 256-byte space.
// Every access preserves its width (especially W1C status bits).
uacpi_status uacpi_kernel_pci_device_open(uacpi_pci_address a,uacpi_handle* out){
    if(a.segment||a.device>31||a.function>7)return UACPI_STATUS_NOT_FOUND;
    *out=(void*)(uintptr_t)(0x80000000u|(unsigned(a.bus)<<16)|(unsigned(a.device)<<11)|(unsigned(a.function)<<8));return UACPI_STATUS_OK;
}
void uacpi_kernel_pci_device_close(uacpi_handle){}
#define BATTERY_PCI_READ(bits,type,insn) \
uacpi_status uacpi_kernel_pci_read##bits(uacpi_handle h,uacpi_size offset,type* out){ \
    if(offset>256-sizeof(type)||(offset&(sizeof(type)-1)))return UACPI_STATUS_INVALID_ARGUMENT; \
    TtyIrqGuard guard;uint32_t address=(uintptr_t)h|(offset&~3u);uint16_t port=0xcfc+(offset&3); \
    asm volatile("outl %0, %1"::"a"(address),"Nd"((uint16_t)0xcf8):"memory"); \
    asm volatile(insn " %1, %0":"=a"(*out):"Nd"(port):"memory");return UACPI_STATUS_OK;}
#define BATTERY_PCI_WRITE(bits,type,insn) \
uacpi_status uacpi_kernel_pci_write##bits(uacpi_handle h,uacpi_size offset,type value){ \
    if(offset>256-sizeof(type)||(offset&(sizeof(type)-1)))return UACPI_STATUS_INVALID_ARGUMENT; \
    TtyIrqGuard guard;uint32_t address=(uintptr_t)h|(offset&~3u);uint16_t port=0xcfc+(offset&3); \
    asm volatile("outl %0, %1"::"a"(address),"Nd"((uint16_t)0xcf8):"memory"); \
    asm volatile(insn " %0, %1"::"a"(value),"Nd"(port):"memory");return UACPI_STATUS_OK;}
BATTERY_PCI_READ(8,uacpi_u8,"inb")
BATTERY_PCI_READ(16,uacpi_u16,"inw")
BATTERY_PCI_READ(32,uacpi_u32,"inl")
BATTERY_PCI_WRITE(8,uacpi_u8,"outb")
BATTERY_PCI_WRITE(16,uacpi_u16,"outw")
BATTERY_PCI_WRITE(32,uacpi_u32,"outl")
#undef BATTERY_PCI_READ
#undef BATTERY_PCI_WRITE
}
#endif
