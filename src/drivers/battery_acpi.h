#ifndef WYZAR_BATTERY_ACPI_H
#define WYZAR_BATTERY_ACPI_H
#include <uacpi/uacpi.h>
#include <uacpi/utilities.h>
#include <uacpi/resources.h>
#include <uacpi/opregion.h>
#include <uacpi/context.h>
#include "battery.h"
#include "battery_ec_wait.h"
#include "thinkpad_audio.h"
extern "C" uacpi_bool wyzar_acpi_owns_global_lock(void);

// All AML runs on the BSP power worker (or the boot task before PCI setup).
// SCI is polled, with its PIC line left masked; this also services firmware
// Global Lock handoffs while AML waits. Never claim a live/shared interrupt.
namespace battery_acpi {
static uacpi_interrupt_handler sci=nullptr;
static void* sci_context=nullptr;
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
static uint32_t failed_address=0,failed_status=0;
static bool ec_healthy(){for(unsigned i=0;i<ec_count;++i)if(ecs[i].failed)return false;return true;}
static uacpi_namespace_node* nodes[battery::max_packs]{};
static unsigned node_count=0;
static battery::InfoCache information[battery::max_packs]{};
static uint64_t info_reads=0,ec_transactions=0,ec_wait_sleeps=0,last_sample_ms=0,last_sample_cpu_us=0;
static uacpi_namespace_node* adapters[8]{};
static unsigned adapter_count=0;
static bool ready=false;
static vnode* report_node=nullptr;
static char report_text[4096];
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
        auto input=[](uint16_t port){return inb(port);};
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
                ec->failed=true;failed_address=rw->address+i;failed_status=inb(ec->control);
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
static void initialize(){
    EcOwnership ownership;
    uacpi_context_set_log_level(UACPI_LOG_WARN);
    uacpi_context_set_loop_timeout(2);
    uacpi_status status=uacpi_initialize(UACPI_FLAG_NO_ACPI_MODE|UACPI_FLAG_BAD_CSUM_FATAL);
    if(status==UACPI_STATUS_OK)status=uacpi_namespace_load();
    if(status!=UACPI_STATUS_OK){print((char*)"Battery: ACPI namespace unavailable");print((char*)uacpi_status_to_string(status));return;}
    if(uacpi_enter_acpi_mode()!=UACPI_STATUS_OK)print((char*)"Battery: ACPI mode transition failed; readings may be unavailable");
    uacpi_find_devices("PNP0C09",discover_ec,nullptr);
    // Deliberately don't initialize unrelated devices or enable GPEs. Battery
    // methods and EC _REG are sufficient on control-method implementations;
    // firmware requiring further initialization reports unavailable readings.
    uacpi_namespace_for_each_child(uacpi_namespace_root(),discover_power,nullptr,UACPI_OBJECT_DEVICE_BIT,UACPI_MAX_DEPTH_ANY,nullptr);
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
    auto before=adapter_state();
    if(previous_adapter.known&&before.known&&previous_adapter.connected!=before.connected)
        for(unsigned i=0;i<node_count;++i)information[i].next=0;
    for(unsigned i=0;i<node_count;++i){
        auto& p=packs[i];p.detected=true;uacpi_u32 sta=0;
        if(!ec_healthy())continue;
        if(uacpi_eval_sta(nodes[i],&sta)!=UACPI_STATUS_OK)continue;
        p.presence_known=true;p.present=(sta&0x11)==0x11;
        auto& cached=information[i];
        if(!p.present){cached.absent();continue;}
        uint32_t info[9],state[4];
        if(cached.due(g_tick_count)){
            ++info_reads;
            if(package(nodes[i],"_BIX",info,9)&&info[0]<=1)cached.store(g_tick_count,true,info[1],info[3],info[5]);
            else if(package(nodes[i],"_BIF",info,9))cached.store(g_tick_count,true,info[0],info[2],info[4]);
            else cached.store(g_tick_count,false);
        }
        if(cached.valid){p.units=cached.units;p.full=cached.full;p.voltage=cached.voltage;}
        if(package(nodes[i],"_BST",state,4)){p.state=state[0];p.rate=state[1];p.remaining=state[2];voltages[i]=state[3];}
    }
    auto after=adapter_state();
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
    {TtyIrqGuard guard;scheduler_account_cpu(scheduler_cycles());last_sample_cpu_us=(g_current_task->cpu_cycles-cpu_started)/(tsc_hz/1000000);}
    resources::copy(report_text,sizeof(report_text),"Wyzar battery report v1\nbackend=ACPI control-method (polling)\n");
    report_number("sample_tick_ms=",g_tick_count);report_number("battery_slots=",node_count);report_number("embedded_controllers=",ec_count);
    report_number("sample_elapsed_ms=",last_sample_ms);report_number("info_reads_total=",info_reads);report_number("ec_transactions_total=",ec_transactions);
    report_number("sample_cpu_us=",last_sample_cpu_us);
    report_number("ec_wait_sleeps_total=",ec_wait_sleeps);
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
    return s;
}
static void service(){
    if(!ready){
        const char* message="Wyzar battery report v1\nbackend=unavailable (see /run/boot.log)\n";
        if(report_node)ramfs_write(report_node,message,strlen(message),0);
        task_exit();return;
    }
    battery::Warning warnings{};battery::Snapshot previous{};unsigned steady=0;
    uint64_t next=0;
    for(;;){
        {EcOwnership ownership;dispatch();drain();}
        if(g_tick_count>=next){
            battery::Snapshot s;
            {EcOwnership ownership;s=sample();}
            next=g_tick_count+5000; // A slow firmware call must not trigger back-to-back polls.
            // Require three consecutive comparable rate estimates before displaying time.
            if(s.minutes>=0&&previous.minutes>=0&&s.minutes>=previous.minutes-3&&s.minutes<=previous.minutes+3)++steady;else steady=0;
            previous=s;if(steady<2)s.minutes=-1;
            // RAM-only diagnostic file survives system-root switches and never
            // wakes a USB disk. Publish only from the BSP service task.
            if(report_node){uint64_t length=strlen(report_text);ramfs_write(report_node,report_text,length,0);ramfs_truncate(report_node,length);}
            unsigned warning=warnings.update(s);
            {TtyIrqGuard guard;
             if(!battery::equal(battery::value,s)||battery::warning!=warnings.level){
                 battery::value=s;battery::warning=warnings.level;++battery::revision;}
             if(warning){battery::alert=warning;++battery::revision;}}
        }
        sleep_ms(250);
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
void* uacpi_kernel_alloc(uacpi_size size){return kmalloc(size);}
void uacpi_kernel_free(void* p){kfree(p);}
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
