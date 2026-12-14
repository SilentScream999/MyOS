#ifndef WYZAR_ACPI_S3_PROBE_H
#define WYZAR_ACPI_S3_PROBE_H

#include <uacpi/sleep.h>
#include "usb_wake_retry.h"
#include "acpi_s3_platform.h"
extern "C" uacpi_i32 uacpi_memcmp(const void*,const void*,uacpi_size);

namespace acpi_s3_probe {
static bool resumed = false;
static bool runtime_requested = false;
static bool runtime_available = false;
static bool pending = false;
static unsigned completed_desktop_wakes=0;
static bool native_probe = false;
static bool automatic_runtime = false;
static bool system_disk_missing = false;
static bool reset_on_wake = false;
static bool e470_requested();

__attribute__((used, section(".limine_requests")))
static volatile limine_executable_cmdline_request cmdline = {
    .id = LIMINE_EXECUTABLE_CMDLINE_REQUEST,
    .revision = 0
};

static bool requested(const char* mode){
#if !ACPI_S3_PROBE
    if(strcmp(mode,"e470-s3")!=0&&strcmp(mode,"e470-s3-blitter")!=0&&strcmp(mode,"e470-s3-smp")!=0)return false;
#endif
    const auto* response=cmdline.response;
    return response&&response->cmdline&&strcmp(response->cmdline,mode)==0;
}

static bool os_requested(){
    return automatic_runtime||requested("e470-s3")||requested("e470-s3-blitter")||requested("e470-s3-smp");
}
static bool multicore_requested(){return automatic_runtime||requested("e470-s3-smp");}

static bool desktop_requested(){
    return os_requested()||requested("e470-s3-desktop")||requested("e470-s3-desktop-gpu");
}

extern "C" {
extern const uint8_t s3_wake_start[],s3_wake_end[],s3_wake_segment[],s3_wake_gdt_base[],s3_wake_gdt[];
extern const uint8_t s3_wake_protected[],s3_wake_protected_target[],s3_wake_long[],s3_wake_long_target[];
extern const uint8_t s3_wake_base[],s3_wake_root[],s3_wake_efer[],s3_wake_return[];
extern const uint8_t s3_wake_cpu[];
extern const uint8_t s3_wake_reset_check[];
extern const uint8_t s3_wake_off_port[],s3_wake_off_request[];
int s3_probe_enter(uint16_t port,uint16_t control);
void s3_probe_resume();
}

static void trace(const char* text){
    if(native_probe){print((char*)text);return;}
    for(;*text;++text)outb(0xe9,(uint8_t)*text);
}
static void trace_detail(const char* text){
    // QEMU's debug port remains available to the regression harness without
    // adding desktop log output or firmware reads to the production build.
    if(!native_probe||POWER_DIAGNOSTICS)trace(text);
}
static void trace_result(bool ok,const char* success,const char* failure){
    if(ok)trace_detail(success);else trace(failure);
}
[[noreturn]] static void finish(unsigned code){
    if(!native_probe)asm volatile("outl %0, $0xf4" :: "a"(code));
    for(;;)asm volatile("cli; hlt");
}
static uint64_t low_wake_page(){
    // The general PMM deliberately never hands out conventional memory.
    // Take one aligned USABLE page for this probe, clear of the vectors,
    // BDA, and firmware regions at the top of conventional memory.
    auto* map=memmap_req.response;
    if(!map)return 0;
    for(uint64_t i=0;i<map->entry_count;++i){
        auto* entry=map->entries[i];
        if(entry->type!=LIMINE_MEMMAP_USABLE||entry->base>=0x80000)continue;
        auto start=entry->base<0x10000?0x10000:entry->base;
        start=(start+PAGE_SIZE-1)&~(PAGE_SIZE-1);
        if(start+PAGE_SIZE<=0x80000&&start-entry->base<=entry->length&&
           PAGE_SIZE<=entry->length-(start-entry->base))return start;
    }
    return 0;
}

static bool keyboard_command(uint8_t command){
    return ps2_keyboard_command(command);
}

// Called by desktop S3 under EcOwnership. Use the same EC, Global Lock and
// bounded byte reads as AML. The fields come from the profiled E470 DSDT.
static void log_hotkey_interrupts(const char* phase){
    if(!POWER_DIAGNOSTICS)return;
    if(!native_probe||!runtime_requested||!thinkpad_audio::supported||
       !thinkpad_audio::hotkey_firmware())return;
    acpi_fadt* fadt=nullptr;
    if(uacpi_table_fadt(&fadt)!=UACPI_STATUS_OK||!fadt||
       fadt->pm1a_cnt_blk!=0x1804||fadt->gpe0_blk!=0x1880)return;
    trace(phase);
    // Captured E470 PMBASE 0x1800. Intel PCH SMI_EN/SMI_STS are dwords
    // at offsets 0x30/0x34. Reads preserve pending W1C status bits.
    const uint16_t ports[]={0x1830,0x1834};
    for(uint16_t port:ports){
        uint32_t value;
        asm volatile("inl %1, %0":"=a"(value):"Nd"(port):"memory");
        POWER_DETAIL(thinkpad_audio::log_hex(port==0x1830?"Hotkeys: SMI_EN":"Hotkeys: SMI_STS",value));
    }
}

static void log_fn_wake_state(const char* phase){
    if(!POWER_DIAGNOSTICS)return;
    if(!native_probe||!runtime_requested||!thinkpad_audio::supported||
       thinkpad_audio::failed||!thinkpad_audio::hotkey_firmware())return;
    trace(phase);
    log_hotkey_interrupts("Hotkeys: firmware interrupt snapshot\n");
    for(unsigned i=0;i<battery_acpi::ec_count;++i){
        auto& ec=battery_acpi::ecs[i];
        if(ec.control!=thinkpad_audio::control_port||ec.data!=thinkpad_audio::data_port)continue;
        struct Field {uint8_t address,mask;const char* name;};
        const Field fields[]={
            {0x15,0x04,"EC event enable (HAM5 bit 2)"},
            {0x00,0x08,"EC Fn enable (HFNE)"},
            {0x0e,0x03,"EC Fn state (HFNS)"},
            {0x03,0x60,"EC audio key mode (HAUM)"},
            {0x3a,0x01,"EC sleep handoff (HCMU)"}
        };
        for(const auto& field:fields){
            uacpi_region_rw_data read{};
            read.region_context=&ec;read.address=field.address;read.byte_width=1;
            auto status=battery_acpi::ec_region(UACPI_REGION_OP_READ,&read);
            if(status!=UACPI_STATUS_OK){
                POWER_DETAIL(thinkpad_audio::log_hex("EC snapshot read failed at",field.address));
                return;
            }
            POWER_DETAIL(thinkpad_audio::log_hex(field.name,read.value&field.mask));
        }
        return;
    }
    trace("s3: matching EC unavailable for Fn snapshot\n");
}

// These HKEY methods use the firmware SMI mailbox. Call under EcOwnership
// so battery AML and ThinkPad audio initialization cannot interleave calls.
static bool read_media_key_state(const char* label,uacpi_u64& state){
    auto status=uacpi_eval_simple_integer(uacpi_namespace_root(),
        "\\_SB.PCI0.LPC.EC.HKEY.GMKS",&state);
    if(status!=UACPI_STATUS_OK){
        thinkpad_audio::log_hex("FnLock: GMKS evaluation failed",status);
        return false;
    }
    if(label)POWER_DETAIL(thinkpad_audio::log_hex(label,state));
    // Known GMKS results encode FnLock in bit zero. Other replies may
    // describe a different firmware interface or an unsupported command.
    return state==0x602||state==0x603;
}

// The E470 Windows trace evaluates _SST after _PTS and after _WAK.
// Its AML sends EC LED/beep commands, so this is a firmware transaction,
// not merely a desktop indicator. An optional indicator failure must not
// prevent an otherwise working suspend or resume.
static void system_status(unsigned state){
    if(acpi_s1::method("\\_SI._SST",state))
        trace_detail(state==3?"s3: firmware sleeping status completed\n":"s3: firmware working status completed\n");
    else
        trace("s3: firmware system status method failed\n");
}

static void restore_media_key_state(uacpi_u64 saved){
    uacpi_u64 current=0;
    if(!read_media_key_state("FnLock: GMKS after device resume",current))return;
    // A same-state SMKS write left the E470 row unresponsive. Exercise both
    // states, always attempting to restore the saved value on the second pass.
    // Allocate both arguments before changing firmware state.
    uacpi_object* values[]={uacpi_object_create_integer((saved&1)^1),
                            uacpi_object_create_integer(saved&1)};
    if(!values[0]||!values[1]){
        for(auto* value:values)if(value)uacpi_object_unref(value);
        trace("FnLock: could not allocate SMKS arguments\n");return;
    }
    bool restored=false;
    for(unsigned step=0;step<3;++step){
        // The third call retries only the saved state if the second failed.
        if(step==2&&restored)break;
        uacpi_object_array args{&values[step?1:0],1};
        uacpi_u64 reply=0;
        auto status=uacpi_eval_integer(uacpi_namespace_root(),
            "\\_SB.PCI0.LPC.EC.HKEY.SMKS",&args,&reply);
        POWER_DETAIL(thinkpad_audio::log_hex("FnLock: SMKS evaluation status",status));
        POWER_DETAIL(thinkpad_audio::log_hex("FnLock: SMKS firmware reply",reply));
        uacpi_u64 expected=step?saved:(saved^1);
        bool matched=false;
        // SMI completion can precede the EC applying its keyboard setting.
        // Allow up to 250 ms before judging the requested transition.
        for(unsigned attempt=0;attempt<25&&status==UACPI_STATUS_OK;++attempt){
            sleep_ms(10);
            if(!read_media_key_state(nullptr,current))break;
            if(current==expected){matched=true;break;}
        }
        POWER_DETAIL(thinkpad_audio::log_hex(step?"FnLock: GMKS restored":"FnLock: GMKS alternate",current));
        if(step)restored=matched;
        if(matched)
            trace_detail("FnLock: requested state verified\n");
        else trace("FnLock: requested state could not be verified\n");
        if(!step&&!matched)trace("FnLock: restoring saved state after alternate-state timeout\n");
    }
    for(auto* value:values)uacpi_object_unref(value);
}

static bool reset_ps2_keyboard(){
    if(!keyboard_command(0xff)){
        trace("s3: keyboard device reset command failed\n");return false;
    }
    const uint64_t start=rdtsc_val();
    while(rdtsc_val()-start<_usb_tsc_hz()){
        uint8_t status=inb(PS2_STATUS);
        if(!(status&1)){asm volatile("pause");continue;}
        uint8_t reply=inb(PS2_DATA);
        if(status&0xe0)continue;
        POWER_DETAIL(thinkpad_audio::log_hex("s3: keyboard device self-test reply",reply));
        if(reply==0xaa)return true;
        if(reply==0xfc||reply==0xfd)return false;
    }
    trace("s3: keyboard device self-test timeout\n");
    return false;
}

static bool restore_ps2_keyboard(uint8_t config){
    // The IRQ handler consumes controller-translated set 1.
    constexpr uint8_t irq_keyboard=1u<<0, clock_disabled=1u<<4, translate=1u<<6;
    config=(config|irq_keyboard|translate)&~clock_disabled;
    ps2_command(0x60);
    // A translated keyboard stays translated during reconnect. Only the
    // emulated path needs raw replies while explicitly choosing scan set 2.
    ps2_write(native_probe ? config&~3u : config&~(3u|translate));
    // FF resets the keyboard device itself, including its command state.
    // Keep the E470 translated while waiting for the keyboard's BAT reply.
    bool configured=reset_ps2_keyboard();
    trace_result(configured,"s3: keyboard device reset verified\n","s3: keyboard device reset failed\n");
    // Windows 10 I8xInitializeKeyboard (also reached by the D0 worker)
    // clears translation after BAT, then restores typematic and LEDs before
    // turning translation back on. FF/F4 alone skips that initialization.
    // Wyzar has no lock-LED state; use all off and the shared boot repeat.
    if(configured){
        ps2_command(0x60);
        ps2_write(config&~(3u|translate));
        bool repeat=ps2_keyboard_repeat();
        trace_result(repeat,"s3: keyboard typematic initialization verified\n","s3: keyboard typematic initialization failed\n");
        // A failed parameter can leave the device waiting for it. Skip LED
        // programming in that case and reset command state below.
        bool indicators=repeat&&keyboard_command(0xed)&&keyboard_command(0);
        trace_result(indicators,"s3: keyboard indicator initialization verified\n","s3: keyboard indicator initialization incomplete\n");
        configured=repeat&&indicators;
        if(!configured){
            bool recovered=reset_ps2_keyboard();
            trace_result(recovered,"s3: keyboard command state recovered after initialization failure\n","s3: keyboard command state recovery failed\n");
        }
        // Always restore the parser's translation mode, including failures.
        ps2_command(0x60);
        ps2_write(native_probe?config&~3u:config&~(3u|translate));
    }
    if(!native_probe)configured=configured&&keyboard_command(0xf0)&&keyboard_command(2);
    bool scanning=keyboard_command(0xf4);
    ps2_command(0x60);
    ps2_write(config);
    if(native_probe){
        ps2_command(0x20);
        const uint64_t start=rdtsc_val();
        bool verified=false;
        while(rdtsc_val()-start<_usb_tsc_hz()/4){
            uint8_t status=inb(PS2_STATUS);
            if(!(status&1)){asm volatile("pause");continue;}
            uint8_t actual=inb(PS2_DATA);
            if(status&0xe0)continue;
            verified=actual==config;
            POWER_DETAIL(thinkpad_audio::log_hex("s3: translated PS/2 reconnect configuration",actual));
            break;
        }
        configured=configured&&verified;
        trace_result(configured&&scanning,"s3: translated keyboard reconnect verified\n","s3: translated keyboard reconnect failed\n");
    }
    ps2_e0_prefix=false;
    ps2_shift_held=ps2_ctrl_held=ps2_alt_held=false;
    ps2_gui_held=0;
    ps2_clipboard_enter=ps2_clipboard_v=false;
    ps2_pressed_count=0;
    g_audio_hotkeys.held=g_audio_hotkeys.repeating=0;
    g_audio_hotkeys.repeat_at=0;
    memset(ps2_pressed,0,sizeof(ps2_pressed));
    ps2_win_tap={};
    g_kbd_modifiers=0;
    return configured&&scanning;
}

static bool tcg_hypervisor(){
    uint32_t a,b,c,d;
    timer_cpuid(1,a,b,c,d);
    if(!(c&(1u<<31)))return false;
    timer_cpuid(0x40000000,a,b,c,d);
    return b==0x54474354&&c==0x43544743&&d==0x47435447; // TCGTCGTCGTCG
}
static bool is_tcg(){return (g_smp_online_cpus==1||multicore_requested())&&tcg_hypervisor();}

// Firmware S3 can leave the i8042 emulation in a stale state even when normal
// keys still arrive. Restore both ports after this controller self-test.
static bool reset_ps2_controller(uint8_t config){
    ps2_command(0x60);
    ps2_write((config|0x30u)&~3u);
    for(unsigned i=0;i<32&&(inb(PS2_STATUS)&1);++i)inb(PS2_DATA);
    uint64_t start=rdtsc_val();
    while(inb(PS2_STATUS)&2){
        if(rdtsc_val()-start>=_usb_tsc_hz()/4){
            trace("s3: PS/2 controller reset input timeout\n");return false;
        }
        asm volatile("pause");
    }
    outb(PS2_COMMAND,0xaa);
    start=rdtsc_val();
    while(rdtsc_val()-start<_usb_tsc_hz()/4){
        uint8_t status=inb(PS2_STATUS);
        if(!(status&1)){asm volatile("pause");continue;}
        uint8_t reply=inb(PS2_DATA);
        if(status&0xe0)continue;
        POWER_DETAIL(thinkpad_audio::log_hex("s3: PS/2 controller self-test reply",reply));
        return reply==0x55;
    }
    trace("s3: PS/2 controller self-test reply timeout\n");
    return false;
}

// Called with interrupts masked after keyboard setup. Keep command responses
// out of the IRQ12 six-byte packet parser until the touchpad is streaming.
static bool touchpad_ready=false;
static bool auxiliary_command(uint8_t command){
    for(unsigned retry=0;retry<3;++retry){
        mouse_write(command);
        uint64_t start=rdtsc_val();
        while(rdtsc_val()-start<_usb_tsc_hz()/4){
            uint8_t status=inb(PS2_STATUS);
            if(!(status&1)){asm volatile("pause");continue;}
            uint8_t value=inb(PS2_DATA);
            if((status&0xe0)!=0x20)continue;
            if(value==0xfa)return true;
            if(value==0xfe)break;
        }
    }
    return false;
}

// Linux's serio suspend calls atkbd_cleanup and psmouse_cleanup before the
// i8042 parent restores BIOS ownership. Returning only the controller byte
// leaves our Synaptics absolute protocol active when firmware takes over.
// These are standard device commands, not guessed EC or OEM enable bits.
static void prepare_ps2_firmware(uint8_t config){
    bool keyboard=keyboard_command(0xf6);
    trace_result(keyboard,"s3: keyboard defaults prepared for firmware\n","s3: keyboard firmware cleanup failed\n");
    bool relative=auxiliary_command(0xf5)&&auxiliary_command(0xe6);
    for(unsigned pair=0;relative&&pair<4;++pair)
        relative=auxiliary_command(MOUSE_CMD_SET_RES)&&auxiliary_command(0);
    relative=relative&&auxiliary_command(0xf3)&&auxiliary_command(0x14);
    // F6/F4 completes psmouse's firmware cleanup, following its mode reset.
    // Do not append commands if a mode parameter may still be outstanding.
    bool defaults=relative&&auxiliary_command(0xf6);
    bool enabled=defaults&&auxiliary_command(0xf4);
    trace_result(relative&&defaults&&enabled,"s3: touchpad relative mode prepared for firmware\n","s3: touchpad firmware cleanup incomplete\n");
    bool controller=reset_ps2_controller(config);
    trace_result(controller,"s3: PS/2 controller suspend reset verified\n","s3: PS/2 controller suspend reset failed\n");
    trace_result(keyboard&&relative&&defaults&&enabled&&controller,
        "s3: PS/2 firmware handoff cleanup verified\n",
        "s3: PS/2 firmware handoff cleanup incomplete\n");
}

static bool restore_touchpad(uint8_t config){
    ps2_command(0xad);
    ps2_command(0xa8);
    for(unsigned i=0;i<32&&(inb(PS2_STATUS)&1);++i)inb(PS2_DATA);
    auto ack=auxiliary_command;
    bool ok=ack(0xf5)&&ack(0xe6);
    for(int shift=6;ok&&shift>=0;shift-=2)
        ok=ack(MOUSE_CMD_SET_RES)&&ack((0x81>>shift)&3);
    ok=ok&&ack(0xf3)&&ack(0x14)&&ack(MOUSE_CMD_ENABLE);
    packet_idx=0;prev_x=prev_y=-1;prev_z=0;prev_w=255;
    touch_scroll.reset();trackpoint_scroll.reset();
    active_clickpad_click=pt_buttons_state=tp_buttons_state=0;
    ps2_command(0x60);
    ps2_write((config|0x43)&~0x30u);
    irq_register(12,synaptics_irq_handler);
    return ok;
}

static bool get_legacy_s3(acpi_fadt*& fadt,unsigned& type){
    return battery_acpi::ready&&uacpi_table_fadt(&fadt)==UACPI_STATUS_OK&&fadt&&
           acpi_s1::sleep_type("\\_S3",type)&&!(fadt->flags&ACPI_HW_REDUCED_ACPI)&&
           !fadt->pm1b_cnt_blk&&!fadt->pm1b_evt_blk&&fadt->pm1a_cnt_blk&&
           fadt->pm1a_cnt_blk<=0xfffe&&fadt->pm1_cnt_len==2&&
           fadt->pm1a_evt_blk&&fadt->pm1a_evt_blk<=0xfffc&&fadt->pm1_evt_len==4;
}

struct WakePowerOff {
    uint16_t port=0, request=0;
    void signal()const{
        outw_acpi(port,request);
        outw_acpi(port,request|ACPI_PM1_CNT_SLP_EN_MASK);
    }
};

// Compare the firmware's running pipes across S3, before GPU bring-up.
// A lost BAR or disabled memory decoding makes the sample inconclusive.
static bool display_test_requested(){
    return requested("e470-s3-scanout")||requested("e470-s3-planes")||
           requested("e470-s3-report")||requested("e470-s3-restore");
}

static bool display_mapped(){
    const auto& gpu=g_igpu;
    if(!gpu.found||gpu.devid!=0x5916||!gpu.mmio_virt||!gpu.mmio_phys||gpu.mmio_size<0x72044)return false;
    auto config=[&](unsigned offset){
        return pci_cfg_read32(gpu.ecam_virt_base,gpu.ecam_start,gpu.bus,gpu.dev,gpu.fn,offset);
    };
    if(config(0)!=0x59168086||!(config(4)&2))return false;
    uint32_t bar=config(0x10);
    uint64_t address=bar&~15u;
    if((bar&6)==4)address|=(uint64_t)config(0x14)<<32;
    return address==gpu.mmio_phys;
}

static int display_mask(bool sample_planes){
    const auto& gpu=g_igpu;
    if(!display_mapped())return -1;
    if(sample_planes){
        if(gpu.mmio_size<0x72384)return -1;
        int enabled=0;
        for(unsigned pipe=0;pipe<3;++pipe)for(unsigned plane=0;plane<3;++plane){
            uint32_t reg=0x70180+pipe*0x1000+plane*0x100;
            uint32_t control=*(volatile uint32_t*)(gpu.mmio_virt+reg);
            if(control==UINT32_MAX)return -1;
            if(control&(1u<<31))enabled|=1<<(pipe*3+plane);
        }
        return enabled;
    }
    auto frames=[&](unsigned pipe){
        return *(volatile uint32_t*)(gpu.mmio_virt+0x70040+0x1000*pipe);
    };
    uint32_t before[3];
    for(unsigned i=0;i<3;++i)before[i]=frames(i);
    sleep_ms(250);
    int moving=0;
    for(unsigned i=0;i<3;++i){
        uint32_t after=frames(i);
        if(before[i]==UINT32_MAX||after==UINT32_MAX)return -1;
        if(before[i]!=after)moving|=1<<i;
    }
    return moving;
}

#include "e470_display_resume.h"

// Kaby Lake display MMIO offsets (Linux i915 intel_display_regs.h).
static constexpr uint32_t report_regs[]={0x45400,0x45404,0x42000,0x46010,0x6c058,0x6c05c,
    0x64000,0x6f400,0x7f008,0xc7200,0xc7204,0x70180,0x71180,0x72180,0x7019c};
static constexpr unsigned report_count=sizeof(report_regs)/sizeof(report_regs[0]);
static uint32_t report_values[2][report_count];
static bool report_mapped[2];
struct DesktopWakeTiming {
    uint64_t start, panel, graphics, first_frame, usb, old_deadline_ms;
};
static DesktopWakeTiming wake_timing{};
static void sample_report(unsigned phase){
    report_mapped[phase]=display_mapped()&&g_igpu.mmio_size>=0xc7208;
    if(report_mapped[phase])for(unsigned i=0;i<report_count;++i)
        report_values[phase][i]=*(volatile uint32_t*)(g_igpu.mmio_virt+report_regs[i]);
}

// This image has a fixed FAT16 layout. Only accept the original placeholder
// in its original directory slot and cluster; never allocate or change metadata.
static bool has_report_slot(block_device* disk){
    uint8_t sector[512];
    if(!block_read(disk,0,sector)||sector[510]!=0x55||sector[511]!=0xaa||
       sector[450]!=0xef||uacpi_memcmp(sector+454,"\x00\x08\x00\x00\x00\x00\x04\x00",8))return false;
    if(!block_read(disk,2048,sector)||uacpi_memcmp(sector+43,"WYZARTEST  FAT16   ",19)||
       uacpi_memcmp(sector+11,"\x00\x02\x08\x01\x00\x02\x00\x02",8)||sector[22]!=128||sector[23])return false;
    if(!block_read(disk,2048+257,sector)||uacpi_memcmp(sector+32,"DISPLAY TXT",11)||
       sector[43]!=0x20||uacpi_memcmp(sector+58,"\x02\x00\x00\x02\x00\x00",6))return false;
    static const char marker[]="Wyzar E470 display report v1 - awaiting wake\r\n";
    if(!block_read(disk,2048+289,sector)||uacpi_memcmp(sector,marker,sizeof(marker)-1))return false;
    for(unsigned i=sizeof(marker)-1;i<512;++i)if(sector[i]!=' ')return false;
    return true;
}

static void save_display_report(){
    if(!resumed||!(requested("e470-s3-report")||requested("e470-s3-restore")||desktop_requested()))return;
    block_device* target=nullptr;
    for(int i=0;i<usb_disk_count;++i)if(has_report_slot(&usb_disks[i].disk)){
        if(target)return;
        target=&usb_disks[i].disk;
    }
    if(!target)return;
    char data[512];
    memset(data,' ',sizeof(data));
    static const char heading[]="Wyzar E470 display report v1\r\nMMIO     before   after\r\n";
    memcpy(data,heading,sizeof(heading)-1);
    char* p=data+sizeof(heading)-1;
    auto hex=[&](uint32_t value,bool valid){
        for(int n=28;n>=0;n-=4)*p++=valid?"0123456789abcdef"[(value>>n)&15]:'-';
    };
    static_assert(sizeof(heading)-1+report_count*28<=512);
    for(unsigned i=0;i<report_count;++i){
        // Keep the active panel, port, pipe and plane rows in the desktop
        // report. Use the remaining space for wake latency on real hardware.
        if(desktop_requested()&&(i<6||i>11))continue;
        // Pipe C is unused by this mode. Use its row for the blitter result.
        if(g_sleep_blitter&&report_regs[i]==0x72180)continue;
        hex(report_regs[i],true);*p++=' ';
        hex(report_values[0][i],report_mapped[0]);*p++=' ';
        hex(report_values[1][i],report_mapped[1]);*p++='\r';*p++='\n';
    }
    if(requested("e470-s3-restore")||desktop_requested()){
        const char* label="Restore: ";
        for(;*label;++label)*p++=*label;
        for(const char* s=e470_display::stage;*s&&p<data+510;++s)*p++=*s;
        *p++='\r';*p++='\n';
        if(native_probe&&data+sizeof(data)-p>=7){
            memcpy(p,touchpad_ready?"PS2=1\r\n":"PS2=0\r\n",7);
            p+=7;
        }
        if(g_sleep_blitter&&data+sizeof(data)-p>=7){
            memcpy(p,g_gpu_compose_ready&&g_gpu_compose_hook?"GPU=1\r\n":"GPU=0\r\n",7);
            p+=7;
        }
        if(desktop_requested()){
            auto field=[&](const char* label,uint64_t value,bool valid){
                char digits[24]="pending";
                if(valid)to_str(value,digits);
                size_t length=strlen(label)+strlen(digits)+2;
                if(length>(size_t)(data+sizeof(data)-p))return;
                memcpy(p,label,strlen(label));p+=strlen(label);
                memcpy(p,digits,strlen(digits));p+=strlen(digits);
                *p++='\r';*p++='\n';
            };
            auto elapsed=[&](const char* label,uint64_t timestamp){
                bool valid=wake_timing.start&&timestamp>=wake_timing.start&&tsc_hz>=1000;
                field(label,valid?(timestamp-wake_timing.start)/(tsc_hz/1000):0,valid);
            };
            elapsed("Panel ms=",wake_timing.panel);
            elapsed("Graphics ready ms=",wake_timing.graphics);
            elapsed("First frame ms=",wake_timing.first_frame);
            elapsed("USB ready ms=",wake_timing.usb);
            field("Old frame deadline ahead ms=",wake_timing.old_deadline_ms,wake_timing.old_deadline_ms!=UINT64_MAX);
        }
    }
    uint8_t check[512];
    if(block_write(target,2048+289,data)&&target->flush(target)&&
       block_read(target,2048+289,check)&&!uacpi_memcmp(check,data,512))
        trace_detail("s3: display report saved\n");
}

// The pinned task has yielded on its own stack. Only this CPU's idle
// scheduler stack is discarded at INIT.
static void park_secondary(void* arg){
    auto& cpu=*(SmpCpu*)arg;
    asm volatile("cli; wbinvd":::"memory");
    __atomic_store_n(&cpu.online,0u,__ATOMIC_RELEASE);
    for(;;)asm volatile("hlt");
}

static void verify_secondary(void* arg){
    *(uint32_t*)arg=smp_apic_read(0x20)>>24;
}

static void startup_ipi(uint32_t id,uint32_t command){
    if(!smp_delivery_ready()){trace("s3: CPU startup IPI busy\n");finish(0x11);}
    asm volatile("mfence":::"memory");
    smp_apic_write(0x310,id<<24);
    smp_apic_write(0x300,command);
    if(!smp_delivery_ready()){trace("s3: CPU startup IPI timed out\n");finish(0x11);}
}

static void cpu_delay_us(unsigned us){
    uint64_t start=rdtsc_val();
    while(rdtsc_val()-start<g_smp_tsc_hz*us/1000000)asm volatile("pause");
}

static void suspend(){
    acpi_fadt* fadt=nullptr;
    unsigned type;
    if(!get_legacy_s3(fadt,type)){trace("s3: incompatible firmware\n");finish(0x11);}
    uint16_t s3_event=fadt->pm1a_evt_blk;
    uint64_t low=low_wake_page();
    uint64_t root=create_user_page_table();
    size_t bytes=(uintptr_t)s3_wake_end-(uintptr_t)s3_wake_start;
    if(!low||!root||root>UINT32_MAX||bytes>PAGE_SIZE-256){trace("s3: wake memory unavailable\n");finish(0x11);}
    map_page_in(root,low,low,WRITABLE);
    auto* page=(uint8_t*)(HHDM+low);
    memcpy(page,s3_wake_start,bytes);
    auto offset=[&](const uint8_t* symbol){return (uintptr_t)symbol-(uintptr_t)s3_wake_start;};
    auto patch=[&](const uint8_t* symbol,auto value){memcpy(page+offset(symbol),&value,sizeof(value));};
    patch(s3_wake_segment,(uint16_t)(low>>4));
    patch(s3_wake_reset_check,(uint8_t)reset_on_wake);
    patch(s3_wake_protected_target,(uint32_t)(low+offset(s3_wake_protected)));
    patch(s3_wake_long_target,(uint32_t)(low+offset(s3_wake_long)));
    patch(s3_wake_gdt_base,(uint32_t)(low+offset(s3_wake_gdt)));
    patch(s3_wake_base,(uint32_t)low);
    patch(s3_wake_root,(uint32_t)root);
    patch(s3_wake_efer,(uint32_t)(rdmsr(0xc0000080)&~(1u<<10))); // LMA is read only.
    patch(s3_wake_return,(uint64_t)s3_probe_resume);
    const bool early_off=requested("e470-s3-poweroff");
    const bool stack_off=requested("e470-s3-stack-off");
    const bool kernel_off=requested("e470-s3-kernel-off");
    const bool diagnose=requested("e470-s3-devices");
    WakePowerOff poweroff;
    const bool restore_display=requested("e470-s3-restore")||(native_probe&&runtime_requested);
    const bool report=requested("e470-s3-report")||restore_display;
    // The boot probe runs before xHCI setup. S3 can clear the BAR which
    // firmware assigned; keep it so the first enumeration can reach the stick.
    auto& hc=xhci_hc[0];
    auto usb_config=[&](unsigned reg){return pci_cfg_read32(hc.virt_base,0,hc.bus,hc.dev,hc.fn,reg);};
    bool save_usb=report&&!runtime_requested&&xhci_count==1&&hc.bus==0;
    uint32_t usb_id=save_usb?usb_config(0):0;
    uint32_t usb_low=save_usb?usb_config(0x10):0;
    bool wide=(usb_low&7)==4;
    uint32_t usb_high=save_usb&&wide?usb_config(0x14):0;
    if(report)sample_report(0);
    if(restore_display&&!runtime_requested)e470_display::capture();
    const bool display_test=display_test_requested()&&!report;
    const bool planes=requested("e470-s3-planes");
    int before_display=display_test?display_mask(planes):0;
    if(early_off||stack_off||kernel_off||diagnose||display_test){
        unsigned off;
        if(!acpi_s1::sleep_type("\\_S5",off)||off==type){
            trace("s3: missing distinct S5 state\n");finish(0x11);
        }
        auto port=(uint16_t)fadt->pm1a_cnt_blk;
        uint16_t preserved=inw_acpi(port)&~(ACPI_PM1_CNT_SLP_TYP_MASK|ACPI_PM1_CNT_SLP_EN_MASK);
        poweroff={port,(uint16_t)(preserved|(off<<ACPI_PM1_CNT_SLP_TYP_IDX))};
        if(early_off){
            patch(s3_wake_off_port,poweroff.port);
            patch(s3_wake_off_request,poweroff.request);
        }
    }
    if(diagnose&&(!fadt->pm_tmr_blk||fadt->pm_tmr_blk>0xfffc||fadt->pm_tmr_len!=4||
       (fadt->x_pm_tmr_blk.address&&(fadt->x_pm_tmr_blk.address_space_id!=1||
                                    fadt->x_pm_tmr_blk.address!=fadt->pm_tmr_blk)))){
        trace("s3: diagnostic needs the ACPI PM timer\n");finish(0x11);
    }
    auto pm_tick=[&](){
        uint32_t value;
        asm volatile("inl %w1,%0":"=a"(value):"d"((uint16_t)fadt->pm_tmr_blk));
        return value&0xffffffu;
    };
    uint32_t wake_tick=0;
    auto report_stage=[&](unsigned seconds){
        if(!diagnose)return;
        // The 24-bit PM timer wraps in 4.7 s. Accumulate deltas to time
        // the signal without relying on the PIT interrupt being tested.
        uint64_t elapsed=0;
        uint32_t previous=wake_tick;
        uint64_t deadline=rdtsc_val()+_usb_tsc_hz()*(seconds+10)*2;
        while(elapsed<3579545ull*seconds){
            uint32_t current=pm_tick();
            elapsed+=(current-previous)&0xffffffu;
            previous=current;
            if(rdtsc_val()>deadline)finish(0x11);
            asm volatile("pause");
        }
        poweroff.signal();
        finish(0x11);
    };
    uacpi_table table{};
    if(uacpi_set_waking_vector(low,0)!=UACPI_STATUS_OK||
       uacpi_table_find_by_signature("FACS",&table)!=UACPI_STATUS_OK){
        trace("s3: firmware wake vector unavailable\n");finish(0x11);
    }
    auto* facs=(volatile acpi_facs*)table.ptr;
    bool installed=facs->length>=64&&facs->firmware_waking_vector==low&&!facs->x_firmware_waking_vector;
    uacpi_table_unref(&table);
    log_fn_wake_state("s3: Fn firmware state before sleep preparation\n");
    if(!installed){trace("s3: firmware wake vector unavailable\n");finish(0x11);}
    // Keep IRQ9 masked through firmware and device restore. The worker
    // explicitly rearms it once EC/HKEY initialization is complete.
    battery_acpi::pause_ec_events();
    uint8_t saved_ps2_config=0,pic1_mask=0,pic2_mask=0;
    {
        TtyIrqGuard guard;
        pic1_mask=inb(PIC1_DATA);
        pic2_mask=inb(PIC2_DATA);
        if(pic1_mask&1){trace("s3: active timer is not PIT\n");finish(0x11);}
        // A key release can be queued when Sleep was selected by the keyboard.
        // Drain stale input so it cannot be mistaken for the controller byte.
        for(unsigned count=0;count<32&&(inb(PS2_STATUS)&1);++count)inb(PS2_DATA);
        ps2_command(0x20);
        ps2_wait_read();
        if(!(inb(PS2_STATUS)&1)){trace("s3: no PS/2 configuration\n");finish(0x11);}
        auto ps2_config=inb(PS2_DATA);
        saved_ps2_config=ps2_config;
        bool firmware_cleanup=runtime_requested&&(native_probe||is_tcg());
        if(firmware_cleanup){
            // The auxiliary stream becomes relative until wake restores our
            // absolute mode. Keep both streams out of runtime IRQ parsers
            // across _PTS, matching serio's disabled receive state.
            outb(PIC1_DATA,pic1_mask|0x02);
            outb(PIC2_DATA,pic2_mask|0x10);
            prepare_ps2_firmware(saved_ps2_config);
        }
        if((native_probe||firmware_cleanup)&&ps2_bios_config_valid){
            // Hand the controller to firmware in its boot-time mode, as the
            // Linux i8042 suspend path does. IRQs remain masked here.
            ps2_command(0x60);
            ps2_write((ps2_config|0x30u)&~3u);
            for(unsigned count=0;count<32&&(inb(PS2_STATUS)&1);++count)inb(PS2_DATA);
            ps2_command(0x60);
            ps2_write(ps2_bios_config);
            trace_detail("s3: PS/2 BIOS configuration restored for firmware handoff\n");
        }else if(firmware_cleanup){
            ps2_command(0x60);
            ps2_write(saved_ps2_config);
        }
    }
    if(!acpi_s1::method("\\_PTS",3)){
        trace("s3: firmware preparation failed\n");finish(0x11);
    }
    system_status(3);
    log_fn_wake_state("s3: Fn firmware state after sleep preparation\n");
    {
        TtyIrqGuard guard;
        auto ps2_config=saved_ps2_config;
        uint16_t port=fadt->pm1a_cnt_blk;
        uint16_t enabled=inw_acpi(s3_event+2);
        // The captured E470 FADT has one 32-byte System I/O GPE block.
        // Leave status bits intact; mask run-time events only during S3.
        uint8_t gpe_enabled[16]{};
        bool e470_gpe=native_probe&&fadt->gpe0_blk==0x1880&&fadt->gpe0_blk_len==32&&
                      !fadt->gpe1_blk&&!fadt->x_gpe1_blk.address&&
                      (!fadt->x_gpe0_blk.address||(fadt->x_gpe0_blk.address_space_id==1&&
                        fadt->x_gpe0_blk.address==fadt->gpe0_blk));
        if(e470_gpe){
            for(unsigned i=0;i<sizeof(gpe_enabled);++i){
                uint16_t reg=fadt->gpe0_blk+sizeof(gpe_enabled)+i;
                gpe_enabled[i]=inb(reg);
                outb(reg,0);
            }
        }
        if(e470_requested()){
            outw_acpi(s3_event,ACPI_PM1_STS_PWRBTN_STS_MASK);
            outw_acpi(s3_event+2,ACPI_PM1_EN_PWRBTN_EN_MASK);
        }
        uint16_t pm1=inw_acpi(port)&~ACPI_PM1_CNT_SLP_EN_MASK;
        uint16_t request=(pm1&~ACPI_PM1_CNT_SLP_TYP_MASK)|(type<<ACPI_PM1_CNT_SLP_TYP_IDX);
        outw_acpi(s3_event,ACPI_PM1_STS_WAKE_STS_MASK);
        outw_acpi(port,request);
        trace_detail("s3: requesting suspend\n");
        uint64_t expected_cr3=read_cr3();
        bool multicore=multicore_requested();
        uint32_t svr=0,lint0=0,lint1=0;
        if(multicore){
            svr=smp_apic_read(0xf0);lint0=smp_apic_read(0x350);lint1=smp_apic_read(0x360);
            for(unsigned i=1;i<g_smp_detected_cpus;++i){
                auto& cpu=g_smp_cpus[i];
                if(!cpu.mailbox.submit(park_secondary,&cpu)||!smp_delivery_ready()){
                    trace("s3: CPU park request failed\n");finish(0x11);
                }
                smp_send_work(cpu.lapic_id);
                uint64_t start=rdtsc_val();
                while(__atomic_load_n(&cpu.online,__ATOMIC_ACQUIRE)){
                    if(rdtsc_val()-start>g_smp_tsc_hz){trace("s3: CPU park timeout\n");finish(0x11);}
                    asm volatile("pause");
                }
            }
            g_smp_online_cpus=1;
        }
        if(s3_probe_enter(port,request|ACPI_PM1_CNT_SLP_EN_MASK)!=1||read_cr3()!=expected_cr3){
            trace("s3: wrong CPU context after wake\n");finish(0x11);
        }
        if(runtime_requested){
            wake_timing={};
            wake_timing.start=rdtsc_val();
            wake_timing.old_deadline_ms=UINT64_MAX;
        }
        if(multicore){
            smp_write_msr(0x1b,smp_read_msr(0x1b)|(1u<<11));
            smp_apic_write(0xf0,svr);smp_apic_write(0x350,lint0);smp_apic_write(0x360,lint1);
            smp_apic_write(0x80,0);
            // The BSP has left the low page. Reuse it serially, waiting for
            // each AP to switch to kernel CR3 before changing its argument.
            patch(s3_wake_return,(uint64_t)smp_ap_main);
            for(unsigned i=1;i<g_smp_detected_cpus;++i){
                auto& cpu=g_smp_cpus[i];
                cpu.mailbox.finish();
                patch(s3_wake_cpu,(uint64_t)&cpu);
                asm volatile("wbinvd":::"memory");
                startup_ipi(cpu.lapic_id,0xc500);
                cpu_delay_us(10000);
                uint32_t sipi=0x4600|(uint32_t)(low>>12);
                startup_ipi(cpu.lapic_id,sipi);
                cpu_delay_us(200);
                if(!__atomic_load_n(&cpu.online,__ATOMIC_ACQUIRE))startup_ipi(cpu.lapic_id,sipi);
                uint64_t start=rdtsc_val();
                while(!__atomic_load_n(&cpu.online,__ATOMIC_ACQUIRE)){
                    if(rdtsc_val()-start>g_smp_tsc_hz){trace("s3: CPU restart timeout\n");finish(0x11);}
                    asm volatile("pause");
                }
                uint32_t actual=UINT32_MAX;
                if(!cpu.mailbox.submit(verify_secondary,&actual)||!smp_delivery_ready())finish(0x11);
                smp_send_work(cpu.lapic_id);
                start=rdtsc_val();
                while(!cpu.mailbox.done()){
                    if(rdtsc_val()-start>g_smp_tsc_hz){trace("s3: CPU work timeout\n");finish(0x11);}
                    asm volatile("pause");
                }
                if(actual!=cpu.lapic_id){trace("s3: wrong CPU ran wake job\n");finish(0x11);}
                cpu.mailbox.finish();
                ++g_smp_online_cpus;
            }
            trace_detail("s3: all secondary CPUs verified\n");
        }
        if(stack_off)poweroff.signal();
        if(diagnose)wake_tick=pm_tick();
        trace_detail("s3: returned to original 64-bit kernel stack and CR3\n");
        outw_acpi(port,pm1);
        if(e470_requested()){
            outw_acpi(s3_event,ACPI_PM1_STS_PWRBTN_STS_MASK);
            outw_acpi(s3_event+2,enabled);
        }
        if(e470_gpe)
            for(unsigned i=0;i<sizeof(gpe_enabled);++i)
                outb(fadt->gpe0_blk+sizeof(gpe_enabled)+i,gpe_enabled[i]);
        init_irq();
        init_timer(1000);
        // _WAK can reconfigure the embedded controller. Keep keyboard and
        // auxiliary bytes out of their IRQ parsers until setup completes.
        outb(PIC1_DATA,pic1_mask|0x02);
        outb(PIC2_DATA,pic2_mask|0x10);
    }
    uint64_t tick=g_tick_count;
    uint64_t started=rdtsc_val();
    while(g_tick_count-tick<10&&rdtsc_val()-started<_usb_tsc_hz())asm volatile("pause");
    if(g_tick_count-tick<10){report_stage(12);trace("s3: PIT interrupts did not resume\n");finish(0x11);}
    report_stage(24);
    trace_detail("s3: PIT interrupts resumed\n");
    if(!acpi_s1::method("\\_WAK",3)||uacpi_set_waking_vector(0,0)!=UACPI_STATUS_OK){
        trace("s3: firmware wake completion failed\n");finish(0x11);
    }
    system_status(1);
    log_fn_wake_state("s3: Fn firmware state after firmware wake\n");
    outw_acpi(s3_event,ACPI_PM1_STS_WAKE_STS_MASK);
    destroy_user_page_table(root);
    resumed=true;
    {
        TtyIrqGuard guard;
        if(native_probe||is_tcg()){
            bool reset=reset_ps2_controller(saved_ps2_config);
            trace_result(reset,"s3: PS/2 controller reset verified\n",
                  "s3: PS/2 controller reset failed; restoring saved configuration\n");
        }
        if(restore_ps2_keyboard(saved_ps2_config)){
            trace_detail("s3: keyboard scanning enabled after firmware wake\n");
        }else{
            report_stage(3);
            trace("s3: keyboard configuration incomplete\n");
            if(!native_probe)finish(0x11);
        }
        if(native_probe){
            touchpad_ready=restore_touchpad(saved_ps2_config);
            if(!touchpad_ready)trace("s3: touchpad mode handshake failed\n");
        }
        outb(PIC1_DATA,(inb(PIC1_DATA)&~0x02u)|(pic1_mask&0x02u));
        outb(PIC2_DATA,(inb(PIC2_DATA)&~0x10u)|(pic2_mask&0x10u));
    }
    if(restore_display)e470_display::restore();
    if(restore_display&&runtime_requested)wake_timing.panel=rdtsc_val();
    if(report)sample_report(1);
    if(save_usb&&(usb_id==0x000d1b36||(usb_id&0xffff)==0x8086)&&usb_config(0)==usb_id&&
       !(usb_low&1)&&((usb_low&~15u)||usb_high)&&
       (usb_config(0x10)&15)==(usb_low&15)&&!(usb_config(0x10)&~15u)&&(!wide||!usb_config(0x14))){
        uint16_t command=pci_cfg_read16(hc.virt_base,0,hc.bus,hc.dev,hc.fn,4);
        pci_cfg_write16(hc.virt_base,0,hc.bus,hc.dev,hc.fn,4,command&~6u);
        if(wide)pci_cfg_write32(hc.virt_base,0,hc.bus,hc.dev,hc.fn,0x14,usb_high);
        pci_cfg_write32(hc.virt_base,0,hc.bus,hc.dev,hc.fn,0x10,usb_low);
        pci_cfg_write16(hc.virt_base,0,hc.bus,hc.dev,hc.fn,4,command);
    }
    if(display_test){
        int after_display=display_mask(planes);
        unsigned delay=40;
        if(before_display>0&&after_display>=0)
            delay=(before_display&after_display)?20:5;
        if(planes)
            trace(delay==40?"s3: plane comparison inconclusive\n":delay==20?
                  "s3: firmware plane enabled\n":"s3: firmware planes disabled\n");
        else trace(delay==40?"s3: scanout inconclusive\n":delay==20?
              "s3: firmware pipe advancing\n":"s3: firmware pipe stopped\n");
        sleep_ms(delay*1000);
        poweroff.signal();
    }
    if(kernel_off)poweroff.signal();
    if(requested("e470-s3-kernel-restart")){
        trace("s3: kernel resumed; restarting in 15 seconds\n");
        sleep_ms(15000);
        trace("s3: requesting timed restart\n");
        hardware_reset();
    }
}

static bool e470_requested(){
    return requested("e470-s3-boot-test")||requested("e470-s3-handoff")||
           requested("e470-s3-poweroff")||requested("e470-s3-kernel-restart")||
           requested("e470-s3-stack-off")||requested("e470-s3-kernel-off")||
           requested("e470-s3-devices")||desktop_requested()||display_test_requested();
}

static void boot(){
    const auto* response=cmdline.response;
    bool default_entry=!response||!response->cmdline||!response->cmdline[0];
    if(default_entry){
        acpi_fadt* fadt=nullptr;unsigned type=0;
        if(get_legacy_s3(fadt,type)&&!(fadt->flags&ACPI_PWR_BUTTON)){
            S3BootProfile profile{fadt->hdr.oemid,fadt->hdr.oem_table_id,type,
                fadt->sci_int,fadt->pm1a_evt_blk,fadt->pm1a_cnt_blk,
                g_smp_online_cpus,g_smp_detected_cpus,g_smp_x2apic,tcg_hypervisor(),
                thinkpad_audio::hotkey_firmware(),battery_acpi::ec_delivery.installed};
            auto platform=s3_default_platform(profile);
            automatic_runtime=platform!=S3DefaultPlatform::None;
            if(automatic_runtime){
                print((char*)(platform==S3DefaultPlatform::E470?
                    "[sleep] Automatic E470 S3 backend selected":
                    "[sleep] Automatic QEMU q35 S3 backend selected"));
                if(platform==S3DefaultPlatform::QemuQ35)trace_detail("s3: default boot profile selected\n");
            }
        }
    }
#if !ACPI_S3_PROBE
    if(!os_requested())return;
#endif
    reset_on_wake=response&&response->cmdline&&strcmp(response->cmdline,"e470-s3-handoff")==0;
    if(!is_tcg()){
        if(!e470_requested())return;
        acpi_fadt* fadt=nullptr;
        unsigned type=0;
        if(!get_legacy_s3(fadt,type)||strncmp(fadt->hdr.oemid,"LENOVO",6)||
           strncmp(fadt->hdr.oem_table_id,"TP-R0D  ",8)||type!=5||
           (fadt->flags&ACPI_PWR_BUTTON)||(g_smp_online_cpus!=1&&!multicore_requested())||(inb(PIC1_DATA)&1)||
           !(inw_acpi(fadt->pm1a_cnt_blk)&ACPI_PM1_CNT_SCI_EN_MASK)||!low_wake_page()){
            print((char*)"[s3] E470 boot test skipped: firmware, wake memory or timer incompatible.");
            return;
        }
        native_probe=true;
        print((char*)"[s3] E470: press the power button once after suspend.");
    }
    runtime_requested=desktop_requested()||(!native_probe&&requested("s3-runtime-test"));
    if(!runtime_requested)suspend();
}

// The E470 USB image boots a RAM desktop. Only the single diagnostic stick
// or the existing verified ext4 fixture can be rebound after enumeration.
static bool diagnostic_disk(usb_storage& disk){
    uint8_t boot[512];
    return !disk.dev->parent_hub&&block_read(&disk.disk,2048,boot)&&
        !uacpi_memcmp(boot+43,"WYZARTEST  FAT16   ",19);
}

static int system_disk_index(){
    if(!wy_ext4_system||!wy_ext4_system->mounted)return -1;
    for(int i=0;i<usb_disk_count;++i)
        if(wy_ext4_system->disk==&usb_disks[i].disk&&usb_disks[i].disk.online)return i;
    return -1;
}

static void enable_runtime(){
    acpi_fadt* fadt=nullptr;
    unsigned type;
    if(os_requested()){
        SleepBlock reason=SleepBlock::None;
        if(!runtime_requested||!get_legacy_s3(fadt,type)||
           (multicore_requested()&&(g_smp_online_cpus<2||g_smp_detected_cpus!=g_smp_online_cpus||
                                       g_smp_x2apic)))reason=SleepBlock::S3Platform;
        else if(xhci_count!=1||xhci_hc[0].unavailable)reason=SleepBlock::S3Usb;
        else if(system_disk_index()<0)reason=SleepBlock::S3Disk;
        else if(native_probe){
            const auto& hc=xhci_hc[0];
            if(hc.bus!=0||(pci_cfg_read32(hc.virt_base,0,hc.bus,hc.dev,hc.fn,0)&0xffff)!=0x8086)
                reason=SleepBlock::S3Usb;
            else if(!display_mapped())reason=SleepBlock::S3Display;
            else if(g_sleep_renderer&&(!g_render_ready||!g_gpu_present_ready||!g_gpu_compose_ready))
                reason=SleepBlock::S3Renderer;
        }
        runtime_available=reason==SleepBlock::None;
        g_sleep_block=reason;
        g_sleep_available=runtime_available;
        if(runtime_available)trace_detail("s3: runtime ready\n");
        return;
    }
    runtime_available=runtime_requested&&(!g_gpu_ready||g_sleep_blitter)&&xhci_count==1&&get_legacy_s3(fadt,type);
    if(runtime_available&&desktop_requested()){
        runtime_available=usb_disk_count==1&&!fat_volume_count&&
            diagnostic_disk(usb_disks[0]);
        if(runtime_available&&native_probe){
            const auto& hc=xhci_hc[0];
            runtime_available=display_mapped()&&hc.bus==0&&!hc.unavailable&&
                (pci_cfg_read32(hc.virt_base,0,hc.bus,hc.dev,hc.fn,0)&0xffff)==0x8086;
        }
    }
    if(runtime_available){
        g_sleep_block=SleepBlock::None;
        g_sleep_available=true;
        trace_detail("s3: runtime ready\n");
    }
}

static bool queue_runtime(){
    if(!runtime_available)return false;
    TtyIrqGuard guard;
    pending=true;
    return true;
}

// Rebind each verified transport to its original block_device address. Open
// ext4 and FatFs files keep their vnode, mount and current file position.
struct SleepDisk {
    bool online;
    uint16_t vendor,product;
    uint64_t path,sectors,identity_sector;
    uint8_t mbr[512],header[512];
};
static SleepDisk sleep_disks[USB_DISK_LIMIT];

static uint64_t storage_port_path(USBDevice* dev){
    uint64_t path=0;
    for(;dev;dev=dev->parent_hub)path=(path<<8)|dev->port_num;
    return path;
}

static constexpr bool same_e470_music_port(uint64_t a,uint64_t b){
    // HSP3 and SSP3 on TP-R0D: the Kingston reappears at USB 2 speed
    // after S3 on the same connector. Multi-hop paths are never aliases.
    return (a==16&&b==4)||(a==4&&b==16);
}
static_assert(same_e470_music_port(16,4)&&same_e470_music_port(4,16)&&
              !same_e470_music_port(3,16)&&!same_e470_music_port(0x104,16));

static bool wake_disk_location(usb_storage& disk,const SleepDisk& id){
    if(!disk.disk.online || disk.disk.sectors!=id.sectors ||
       disk.dev->vendor_id!=id.vendor || disk.dev->product_id!=id.product)return false;
    uint64_t path=storage_port_path(disk.dev);
    if(path==id.path)return true;
    return native_probe && !disk.dev->parent_hub && same_e470_music_port(id.path,path) &&
           !(*usb_root_portsc(disk.dev->hc,(unsigned)id.path-1)&1);
}

static bool snapshot_disks(int root,bool diagnostic,int& online){
    online=0;
    for(int i=0;i<usb_disk_count;++i){
        auto& disk=usb_disks[i];
        auto& id=sleep_disks[i];
        id.online=disk.disk.online;
        if(!id.online)continue;
        ++online;
        id.vendor=disk.dev->vendor_id;id.product=disk.dev->product_id;
        id.path=storage_port_path(disk.dev);id.sectors=disk.disk.sectors;
        id.identity_sector=0;
        if(i==root)id.identity_sector=diagnostic?2048:wy_ext4_system->start+2;
        else for(unsigned v=0;v<fat_volume_count;++v){
            if(fat_volumes[v].disk==&disk.disk&&fat_volumes[v].mount_point){
                id.identity_sector=fat_volumes[v].start;break;
            }
        }
        if(!block_read(&disk.disk,0,id.mbr)||!block_read(&disk.disk,id.identity_sector,id.header))return false;
    }
    return true;
}

static bool matches_disk(usb_storage& disk,const SleepDisk& id){
    if(!wake_disk_location(disk,id))return false;
    uint8_t data[512];
    return block_read(&disk.disk,0,data)&&!uacpi_memcmp(data,id.mbr,sizeof(data))&&
        block_read(&disk.disk,id.identity_sector,data)&&!uacpi_memcmp(data,id.header,sizeof(data));
}

// Settle root-port changes before publishing a mounted disk. A reset can
// leave a second connection change pending while the first READ succeeds.
static void settle_wake_storage(int old_count){
    uint64_t start=_usb_rdtsc(), stable_since=0;
    UsbWakeRetry retries[USB_DISK_LIMIT]{};
    usb_wait_for_storage([&]{
        uint64_t now=_usb_rdtsc();
        for(int i=0;i<old_count;++i){
            const auto& id=sleep_disks[i];
            if(!id.online)continue;
            auto* previous=usb_disks[i].dev;
            auto* hc=previous->hc;
            unsigned port=previous->root_port_num-1;
            if(usb_root_changes[hc-xhci_hc][port].replacement){stable_since=0;return false;}
            bool found=false;
            for(int j=old_count;j<usb_disk_count;++j){
                auto& disk=usb_disks[j];
                if(wake_disk_location(disk,id)){
                    unsigned live_port=disk.dev->root_port_num-1;
                    if(usb_root_changes[hc-xhci_hc][live_port].replacement){stable_since=0;return false;}
                    found=true;break;
                }
            }
            if(found)continue;
            stable_since=0;
            // A flash drive can fail its first configuration while powering
            // up. Allow later attempts after the first 500-ms retry too;
            // only this known direct port is reset, leaving other slots running.
            if(!previous->parent_hub &&
               usb_disk_count<usb_disk_limit && (*usb_root_portsc(hc,port)&1)){
                auto* current=usb_root_devices[hc-xhci_hc][port];
                bool eligible=!current||(!current->is_hub && current->vendor_id==id.vendor && current->product_id==id.product);
                if(retries[i].take((now-start)/(_usb_tsc_hz()/1000),eligible)){
                    POWER_DETAIL(thinkpad_audio::log_hex("s3: retrying missing USB storage root port",port+1));
                    POWER_DETAIL(thinkpad_audio::log_hex("s3: USB storage wake retry attempt",retries[i].attempts));
                    usb_root_detach(hc,port);
                    usb_root_enumerate(hc,port,true);
                }
            }
            return false;
        }
        if(!stable_since)stable_since=now;
        return now-stable_since>=_usb_tsc_hz()/4;
    },5000);
}

static void adopt_disk(usb_storage& target,usb_storage& source){
    target=source;target.disk.context=&target;
    source={};
}

static bool restore_disks(int old_count,int root){
    bool root_restored=false;
    for(int i=0;i<old_count;++i){
        auto& old=usb_disks[i];
        old.disk.online=false;
        if(!sleep_disks[i].online)continue;
        for(int j=old_count;j<usb_disk_count;++j){
            auto& replacement=usb_disks[j];
            if(!matches_disk(replacement,sleep_disks[i]))continue;
            if(storage_port_path(replacement.dev)!=sleep_disks[i].path)
                trace_detail("s3: verified USB disk on companion port\n");
            free_phys_pages(old.dma_allocation,(USB_STORAGE_DMA_BYTES*2)/PAGE_SIZE);
            free_phys_page(old.in_ring.phys);free_phys_page(old.out_ring.phys);
            adopt_disk(old,replacement);
            if(i==root)root_restored=true;
            else trace_detail("s3: verified and restored external USB disk\n");
            break;
        }
        if(!old.disk.online)trace("s3: USB disk missing or identity changed after wake\n");
    }
    // New or changed media must acquire a fresh device identity. Leave
    // missing drives offline so an old handle cannot target a replacement.
    int next=old_count;
    for(int j=old_count;j<usb_disk_count;++j){
        if(!usb_disks[j].dev)continue;
        if(next==USB_DISK_LIMIT){
            trace("s3: USB disk table full; additional media unavailable\n");
            break;
        }
        if(next!=j)adopt_disk(usb_disks[next],usb_disks[j]);
        ++next;
    }
    usb_disk_count=next;
    if(root_restored)trace_detail("s3: verified and restored the USB system disk\n");
    return root_restored;
}

// QEMU Standard VGA exposes Bochs display registers on ports 1ce/1cf.
enum VbeRegister : uint16_t { VbeWidth=1, VbeHeight, VbeDepth, VbeEnable, VbeBank,
                             VbeVirtualWidth, VbeVirtualHeight, VbeX, VbeY };
static uint16_t vbe_read(VbeRegister index){
    outw_acpi(0x1ce,index);
    return inw_acpi(0x1cf);
}
static void vbe_write(VbeRegister index,uint16_t value){
    outw_acpi(0x1ce,index);
    outw_acpi(0x1cf,value);
}

struct TestDisplay {
    unsigned device=0;
    uint16_t command=0, registers[VbeY+1]{};
    uint32_t framebuffer_bar=0, mmio_bar=0;
    bool save(uint64_t ecam){
        for(;device<32;++device)
            if(pci_cfg_read32(ecam,0,0,device,0,0)==0x11111234)break;
        if(device==32)return false;
        command=pci_cfg_read16(ecam,0,0,device,0,0x04);
        framebuffer_bar=pci_cfg_read32(ecam,0,0,device,0,0x10);
        mmio_bar=pci_cfg_read32(ecam,0,0,device,0,0x18);
        for(unsigned index=VbeWidth;index<=VbeY;++index)
            registers[index]=vbe_read((VbeRegister)index);
        return (registers[VbeEnable]&1)&&registers[VbeWidth]==fb->width&&
               registers[VbeHeight]==fb->height;
    }
    void restore(uint64_t ecam)const{
        pci_cfg_write16(ecam,0,0,device,0,0x04,0);
        pci_cfg_write32(ecam,0,0,device,0,0x10,framebuffer_bar);
        pci_cfg_write32(ecam,0,0,device,0,0x18,mmio_bar);
        pci_cfg_write16(ecam,0,0,device,0,0x04,command);
        vbe_write(VbeEnable,0);
        vbe_write(VbeWidth,registers[VbeWidth]);
        vbe_write(VbeHeight,registers[VbeHeight]);
        vbe_write(VbeDepth,registers[VbeDepth]);
        vbe_write(VbeEnable,registers[VbeEnable]|0x80); // Retain framebuffer memory.
        vbe_write(VbeBank,registers[VbeBank]);
        vbe_write(VbeVirtualWidth,registers[VbeVirtualWidth]);
        vbe_write(VbeX,registers[VbeX]);
        vbe_write(VbeY,registers[VbeY]);
        inb(0x3da); // Reset the attribute controller flip-flop.
        outb(0x3c0,0x20); // Enable video output.
    }
};

// Run at the top of the USB event loop, outside any active USB transaction.
static volatile bool pause_frames=false,frames_paused=false;

static void release_frames(){
    TtyIrqGuard guard;
    pause_frames=false;
    if(g_smp_compositor_cpu){
        auto& cpu=g_smp_cpus[g_smp_compositor_cpu];
        if(__atomic_exchange_n(&cpu.pinned_dispatch_paused,false,__ATOMIC_RELEASE))
            smp_notify_ready(cpu.pinned_task);
    }
}

// Only the synchronous blitter compositor runs in this entry. The firmware
// scanout remains bound, and the compositor is parked between frames.
static bool park_blitter(){
    uint32_t sequence;
    if(!gpu_emit_fence(&g_gpu,&sequence,false))return false;
    gpu_ring_commit(&g_gpu);
    if(!gpu_fence_wait(&g_gpu,sequence)||!vcs_stop(g_gpu))return false;
    g_gpu_compose_hook=nullptr;
    g_gpu_compose_ready=false;
    g_gpu_ready=false;
    g_gpu.ready=false;
    gpu_forcewake_put();
    return true;
}

static bool resume_blitter(){
    if(!display_mapped()||!gpu_forcewake_get())return false;
    g_gpu_fw_released=false;
    if(!gpu_engine_reset()||!gpu_setup_cache_policy(g_sleep_renderer&&g_gpu_scanout_uncached))return false;
    auto& gpu=g_igpu;
    uint16_t cmd=pci_cfg_read16(gpu.ecam_virt_base,gpu.ecam_start,gpu.bus,gpu.dev,gpu.fn,4);
    pci_cfg_write16(gpu.ecam_virt_base,gpu.ecam_start,gpu.bus,gpu.dev,gpu.fn,4,cmd|4);
    const uint64_t frame_bytes=fb->pitch*fb->height;
    if(!gtt_map_range(IGPU_RING_GFX_ADDR,(uint8_t*)g_gpu.cpu,g_gpu.size)||
       !gtt_map_range(IGPU_FENCE_GFX_ADDR,(uint8_t*)g_gpu.fence_cpu,4096)||
       !gtt_map_range(g_backbuffer_gfx_addr,g_master_backbuffer,frame_bytes)||
       !gtt_map_range(g_gpu_palette_base,(uint8_t*)g_gpu_palette,GPU_RAIN_TILE_BYTES)||
       !gtt_map_range(g_gpu_source_base,g_gpu_recovery_buffer,4096))return false;
    gtt_flush();
    g_gpu_mapping_cache.valid=false;
    g_glass_stage_mapped=false;
    *g_gpu.fence_cpu=0;
    gpu_clflush_nofence(g_gpu.fence_cpu,4);
    gpu_mfence();
    if(gpu_ring_hw_start(&g_gpu,(uint32_t)IGPU_RING_GFX_ADDR))return false;
    // Exercise the same dirty CPU source / GPU destination sharing required
    // for ordinary windows before reattaching the compositor.
    volatile uint32_t* pixels=(volatile uint32_t*)g_gpu_recovery_buffer;
    pixels[0]=0xff13579b;pixels[16]=0;
    gpu_mfence();
    uint32_t sequence;
    if(!gpu_emit_copy(&g_gpu,g_gpu_source_base,128,0,0,g_gpu_source_base,128,16,0,1,1)||
       !gpu_emit_fence(&g_gpu,&sequence,true))return false;
    gpu_ring_commit(&g_gpu);
    if(!gpu_fence_wait(&g_gpu,sequence)||pixels[16]!=0xff13579b)return false;
    g_gpu_ready=true;
    g_gpu_compose_ready=true;
    g_gpu_compose_hook=gpu_compose_scene;
    gpu_status_set("GPU:blitter resumed");
    return true;
}

// The OS entry parks the compositor between frames. Its two scanout buffers
// and RCS page tables stay pinned in RAM, just like the desktop windows.
static void enable_flips(){
    g_gpu_display_flip.front=g_gpu_display_flip.pending=-1;
    for(unsigned i=0;i<2;++i){
        g_gpu_scanout_scene_valid[i]=false;
        g_gpu_scanout_overlay[i]={{-999,-999,0,0},{},0};
#if GPU_CURSOR_SAVE
        g_gpu_cursor_save[i].surface=nullptr;
#endif
    }
    g_master_scanout_damage.invalidate();
    g_gpu_flip_cadence={};
    g_gpu_present_ready=true;
    g_gpu_present_hook=gpu_present_frame;
    wm_dirty_add(0,fb->width-1,0,fb->height-1);
    g_needs_refresh=true;
}

static bool resume_renderer(){
    uint64_t bytes=fb->pitch*fb->height;
    for(unsigned i=0;i<2;++i)
        if(!gtt_map_range(g_gpu_scanout_gfx[i],g_gpu_scanout_cpu[i],bytes))return false;
    if(!gtt_map_range(g_gpu_render_gfx,g_render_storage,GPU_RENDER_OWNED_BYTES))return false;
    gtt_flush();
    if(!render_power_up()||!render_reset()||!render_program_context()||!render_submit(false))return false;
    // Verify a normal textured draw before allowing RCS to target scanout.
    auto* source=(uint32_t*)g_gpu_recovery_buffer;
    auto* target=source+1024;
    for(unsigned i=0;i<256;++i)source[i]=0xff362815;
    memset(target,0,4096);
    gpu_clflush_nofence(source,8192);gpu_mfence();
    if(!render_map(RENDER_SOURCE_VA,(uint8_t*)source,4096)||
       !render_map(RENDER_MASTER_VA,(uint8_t*)target,4096)||
       !render_texture(gpu_render_probe_draw(0,RENDER_SOURCE_VA,RENDER_MASTER_VA)))return false;
    gpu_clflush_nofence(target,4096);gpu_mfence();
    if(target[3*32+3]!=0xff362815||target[0]!=0||
       !render_map(RENDER_MASTER_VA,g_master_backbuffer,bytes))return false;
    g_render_ready=true;
    g_gpu_render_hook=gpu_render_scene;
    enable_flips();
    gpu_status_set("GPU:RCS + page flip resumed");
    return true;
}

// Freeze producers before parking the compositor. Keep all publications,
// surface tokens and prediction references alive across firmware ownership.
struct SleepVideo {
    bool active=false,locked=false;
    uint8_t* memory=nullptr;
    ~SleepVideo(){
        // Process exit may have requested cleanup while this scope held the
        // decoder lock. A retired ticket has no watchdog timer left to reap it.
        if(locked&&vcs_runtime::pending.ticket&&vcs_runtime::pending.abandoned)
            vcs_runtime::finish(0);
        if(locked)__atomic_store_n(&vcs_runtime::lock,0,__ATOMIC_RELEASE);
        if(active){
            __atomic_store_n(&vcs_runtime::sleeping,false,__ATOMIC_RELEASE);
            __atomic_store_n(&gpu_video::sleeping,false,__ATOMIC_RELEASE);
        }
    }
    bool acquire(){
        if(!g_sleep_renderer)return true;
        active=true;
        __atomic_store_n(&vcs_runtime::sleeping,true,__ATOMIC_RELEASE);
        __atomic_store_n(&gpu_video::sleeping,true,__ATOMIC_RELEASE);
        uint64_t started=gpu_tsc();
        while(gpu_tsc()-started<tsc_hz){
            if(!__atomic_exchange_n(&vcs_runtime::lock,1,__ATOMIC_ACQUIRE)){
                if(gpu_video::producers_idle()){
                    locked=true;memory=vcs_memory;return true;
                }
                __atomic_store_n(&vcs_runtime::lock,0,__ATOMIC_RELEASE);
            }
            sleep_ms(1);
        }
        return false;
    }
    static bool media_wake(bool hold){
        render_write(0xa270,hold?0x10001:0x10000);
        uint64_t started=gpu_tsc(),timeout=tsc_hz/20;
        do{
            uint32_t ack=render_read(0xd88);
            if(ack!=UINT32_MAX&&bool(ack&1)==hold)return true;
            asm volatile("pause");
        }while(gpu_tsc()-started<timeout);
        return false;
    }
    bool park(){
        if(!active)return true;
        if(vcs_runtime::pending.ticket&&vcs_runtime::retire_pending())return false;
        if(memory){
            if(!media_wake(true)){media_wake(false);return false;}
            GpuRing ring{};ring.regs=(volatile uint32_t*)(g_igpu.mmio_virt+0x12000);
            bool stopped=vcs_stop(ring),released=media_wake(false);
            if(!stopped||!released)return false;
        }
        trace_detail("s3: video submissions paused; pending result and surfaces retained\n");
        return true;
    }
    void resume(){
        if(!active)return;
        bool ok=g_gpu_ready&&g_render_ready;
        if(ok)ok=gpu_video::restore_mappings();
        if(ok&&memory){
            constexpr unsigned legacy=IGPU_RING_BYTES+4096+avc_probe::bytes;
            ok=gtt_map_range(g_vcs_base,memory,legacy);
            for(unsigned i=0;i<video_pool::count&&ok;++i){
                if(!video_pool::pixels[i])continue;
                uint64_t address=g_vcs_base+IGPU_RING_BYTES+4096+video_pool::surfaces[i].offset();
                ok=gtt_map_range(address,video_pool::pixels[i],video_pool::stride);
            }
            gtt_flush();
            if(ok){
                ok=media_wake(true);
                if(ok){
                    GpuRing ring{};
                    ring.regs=(volatile uint32_t*)(g_igpu.mmio_virt+0x12000);
                    ring.cpu=(volatile uint32_t*)memory;ring.size=IGPU_RING_BYTES;
                    ring.fence_cpu=(volatile uint32_t*)(memory+IGPU_RING_BYTES);
                    ring.fence_gfx=g_vcs_base+IGPU_RING_BYTES;
                    // Command/fence test only: boot decode probes overwrite
                    // live reference pixels and must never run on resume.
                    unsigned result=gpu_vcs_test(ring,(uint32_t)g_vcs_base);
                    POWER_DETAIL(thinkpad_audio::log_hex("s3: VCS wake command test result",result));
                    ok=result==0;
                    bool stopped=vcs_stop(ring);
                    ok=ok&&stopped;
                }
                bool released=media_wake(false);
                ok=ok&&released;
            }
        }
        if(!ok){
            vcs_memory=nullptr;gpu_video::ready=video_pool::ready=false;
            trace("s3: hardware video restore failed; CPU video fallback retained\n");
        }else{
            trace_detail(memory?"s3: hardware video engine and frame mappings resumed\n":"s3: video presentation mappings resumed (decoder unavailable)\n");
        }
    }
};

static bool resume_desktop_cycle(uacpi_u64& saved_media_keys){
    ethernet::SleepNetwork network;
    SleepVideo video;
    hda::SleepAudio audio;
    if(multicore_requested()&&!audio.acquire()){
        trace("s3: audio controller busy; sleep cancelled\n");return false;
    }
    if(!video.acquire()){
        trace("s3: video producer busy; sleep cancelled\n");return false;
    }
    battery_acpi::EcOwnership ec;
    storage_guard storage;
    USBTransactionGuard usb;
    auto* hc=&xhci_hc[0];
    auto pci_read=[hc](unsigned reg){return pci_cfg_read32(hc->virt_base,0,hc->bus,hc->dev,hc->fn,reg);};
    auto pci_write=[hc](unsigned reg,uint32_t value){pci_cfg_write32(hc->virt_base,0,hc->bus,hc->dev,hc->fn,reg,value);};
    int root_index=system_disk_index();
    bool disk_backed=root_index>=0;
    bool desktop_test=desktop_requested();
    bool os_sleep=os_requested();
    bool test_stick=desktop_test&&!os_sleep&&usb_disk_count==1&&!fat_volume_count&&diagnostic_disk(usb_disks[0]);
    bool controller_ok=native_probe?(pci_read(0)&0xffff)==0x8086:pci_read(0)==0x000d1b36;
    if(hc->needsResetting||hc->unavailable||!controller_ok||(desktop_test&&!os_sleep&&!test_stick)||
       (os_sleep&&!disk_backed)||
       (usb_disk_count&&!disk_backed&&!test_stick)){
        trace("s3: runtime USB configuration unsupported\n");
        return false;
    }
    if(!acpi_s1::flush_storage()){
        trace("s3: could not flush mounted volumes\n");
        return false;
    }
    int old_count=usb_disk_count,online=0;
    if(test_stick)root_index=0;
    if(!snapshot_disks(root_index,test_stick,online)){
        trace("s3: could not identify USB storage; sleep cancelled\n");return false;
    }
    TestDisplay display;
    if(native_probe&&!g_sleep_renderer){
        e470_display::capture();
        if(!e470_display::saved){trace("s3: could not capture Intel display; sleep cancelled\n");return false;}
    }else if(!native_probe&&!display.save(hc->virt_base)){
        trace("s3: QEMU Standard VGA mode unavailable\n");
        return false;
    }
    uint32_t bar0=pci_read(0x10);
    uint32_t bar1=pci_read(0x14);
    if(!network.park()){trace("s3: network could not stop; sleep cancelled\n");return false;}
    if(!audio.park()){trace("s3: audio could not stop; sleep cancelled\n");return false;}
    if(desktop_test){
        // A second request may arrive before the previous frame pause has
        // unwound. Only accept an acknowledgement from this suspend cycle.
        if(frames_paused){trace("s3: compositor still resuming\n");return false;}
        pause_frames=true;
        for(unsigned i=0;i<100&&!frames_paused;++i)sleep_ms(5);
        if(!frames_paused){release_frames();trace("s3: compositor busy; sleep cancelled\n");return false;}
    }
    bool resume_cursor=false;
    auto release_desktop=[&](){
        if(resume_cursor){
            // The compositor remains parked, so firmware scanout is still
            // selected while the cursor finds its pipe and verifies its latch.
            if(g_gpu_ready&&g_gpu_present_ready)gpu_cursor_prepare();
            trace_result(g_hw_cursor_update,"s3: hardware cursor resumed\n","s3: software cursor retained after resume\n");
            resume_cursor=false;
        }
        release_frames();
    };
    if(g_sleep_renderer&&g_hw_cursor_update){
        resume_cursor=true;
        if(!gpu_cursor_suspend()){
            trace("s3: cursor firmware handoff failed; sleep cancelled\n");
            release_desktop();return false;
        }
        trace_detail("s3: hardware cursor released for firmware\n");
    }
    if(g_sleep_renderer){
        if(!g_render_ready||g_render_busy||!g_render_uploads_safe||!g_gpu_present_ready||
           !g_gpu_compose_ready||g_gpu_quarantine_sources||g_gpu_direct_back>=0){
            release_desktop();trace("s3: renderer unavailable for suspend\n");return false;
        }
        if(!video.park()){
            release_desktop();trace("s3: video engine could not retire; sleep cancelled\n");return false;
        }
        gpu_present_stop();
        bool firmware_live=fb->address==g_gpu_firmware_scanout&&
            gpu_display_wait(g_gpu_display_plane.original_surface,false,0);
        if(firmware_live){
            g_gpu_display_flip.front=-1;
            e470_display::capture();
        }
        if(!firmware_live||!e470_display::saved){
            if(firmware_live)enable_flips();
            release_desktop();trace("s3: firmware scanout handoff failed\n");return false;
        }
        gpu_release_clock();
        if(!render_reset()){
            render_stop("GPU: RCS suspend reset failed");release_desktop();return false;
        }
        g_render_ready=false;g_gpu_render_hook=nullptr;
        render_write(0xA278,0x00010000);
    }
    bool restart_blitter=(g_sleep_blitter||g_sleep_renderer)&&g_gpu_compose_ready&&g_gpu_ready;
    if(restart_blitter&&!park_blitter()){
        gpu_scene_abort("GPU: sleep blitter stop failed");
        release_desktop();
        return false;
    }
    hc->ops->usbcmd=hc->ops->usbcmd&~1u;
    if(!usb_wait_register(hc,&hc->ops->usbsts,1,1,1000,"halt xHCI for S3")){
        trace("s3: could not halt xHCI\n");finish(0x11);
    }
    trace("s3: suspending live desktop\n");
    if(native_probe&&thinkpad_audio::supported&&!thinkpad_audio::failed&&thinkpad_audio::hotkey_firmware()){
        uacpi_u64 state=0;
        if(read_media_key_state("FnLock: GMKS before sleep",state))saved_media_keys=state;
    }
    suspend();
    audio.woke=true;
    if(restart_blitter&&!resume_blitter()){
        if(!g_gpu_fw_released)gpu_scene_abort("GPU: wake blitter test failed");
        gpu_status_set("GPU:wake failed -> CPU");
    }else if(g_sleep_renderer){
        if(strcmp(e470_display::stage,"backlight enabled")!=0||!resume_renderer()){
            // No desktop submission has used the new context. On any failure
            // leave the firmware buffer selected and retire the engines.
            if(!g_gpu_fw_released){
                if(render_forcewake()){
                    if(!render_reset())g_gpu_quarantine_sources=true;
                    render_write(0xA278,0x00010000);
                }
                gpu_scene_abort("GPU: renderer wake verification failed");
            }
            g_gpu_glass_hook=nullptr;g_cpu_glass_scanout_hook=nullptr;
            gpu_status_set("GPU:RCS wake failed -> CPU");
        }
    }
    if(!native_probe){
        display.restore(hc->virt_base);
        wake_timing.panel=rdtsc_val();
    }
    video.resume();
    wake_timing.graphics=rdtsc_val();
    // The panel and compositor are ready. PS/2 events can now produce visible
    // frames while the USB controller enumerates devices and verifies the disk.
    wm_dirty_add(0,fb->width-1,0,fb->height-1);
    g_needs_refresh=true;
    release_desktop();
    uint16_t command=pci_cfg_read16(hc->virt_base,0,hc->bus,hc->dev,hc->fn,4);
    pci_cfg_write16(hc->virt_base,0,hc->bus,hc->dev,hc->fn,4,command&~6u);
    if((bar0&7)==4)pci_write(0x14,bar1);
    pci_write(0x10,bar0);
    pci_cfg_write16(hc->virt_base,0,hc->bus,hc->dev,hc->fn,4,command);
    usb_disk_limit=old_count+USB_DISK_LIMIT;
    setupUSB(hc);
    if(hc->needsResetting||hc->unavailable){
        trace("s3: xHCI resume failed\n");finish(0x11);
    }
    if(online)settle_wake_storage(old_count);
    usb_disk_limit=USB_DISK_LIMIT;
    if((disk_backed||test_stick)&&!restore_disks(old_count,root_index)){
        trace("s3: USB disk identity could not be verified after wake\n");
        if(test_stick)finish(0x11);
        // Missing system media is an I/O failure, not a CPU failure. Keep
        // old vnodes offline and unwind every owner (storage/USB/EC/audio/
        // video), then rearm input through the usual successful-wake path.
        // Halting here holds those locks forever and freezes the desktop.
        system_disk_missing=true;
        runtime_available=false;
        { TtyIrqGuard guard;
          g_sleep_available=false;g_sleep_block=SleepBlock::S3Disk; }
    }
    if(test_stick){
        wake_timing.usb=rdtsc_val();
        save_display_report();
    }
    trace("s3: live desktop resumed\n");
    return true;
}

static bool service_runtime(){
    {
        TtyIrqGuard guard;
        if(!pending)return false;
        pending=false;
    }
    uacpi_u64 saved_media_keys=0;
    if(!resume_desktop_cycle(saved_media_keys))return false;
    // SleepAudio's destructor has now completed the E470 SAUM/UCMS sequence.
    // Serialize the final HKEY call with the next battery or audio transaction.
    if(native_probe&&battery_acpi::hkey_saved&&!thinkpad_audio::failed){
        battery_acpi::EcOwnership ec;
        battery_acpi::configure_hkey();
        if(saved_media_keys)restore_media_key_state(saved_media_keys);
        battery_acpi::drain_resume_ec_queries();
        battery_acpi::resume_ec_events();
        log_hotkey_interrupts("Hotkeys: firmware interrupts after device resume\n");
    }
    if(native_probe)battery_acpi::start_wake_monitor();
    ++completed_desktop_wakes;
    if(native_probe)POWER_DETAIL(thinkpad_audio::log_hex("s3: completed wake cycles this boot",completed_desktop_wakes));
    if(system_disk_missing){
        trace("s3: system disk missing; desktop remains available\n");
        print((char*)"[storage] System drive missing or changed after wake.");
        print((char*)"[storage] Disk access and further sleep are unavailable.");
        print((char*)"[storage] Reconnect the original boot drive, then restart. Shutdown and Restart remain available.");
        TtyIrqGuard guard;
        if(g_win_log){
            g_win_log->visible=true;
            for(int i=0;i<g_window_count;++i)
                if(g_window_list[i]==g_win_log){wm_raise_window(i);break;}
        }
        wm_dirty_add(0,fb->width-1,0,fb->height-1);g_needs_refresh=true;
    }
    return true;
}
}

#endif
