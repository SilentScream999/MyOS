#ifndef WYZAR_ACPI_S1_H
#define WYZAR_ACPI_S1_H

#include "acpi_s1_sequence.h"
#include <uacpi/tables.h>

// Legacy S1 resumes at the next instruction. S2/S3 resume at the CPU reset
// vector and need a separate firmware trampoline and device restore path.
namespace acpi_s1 {
static Registers registers{};

static bool sleep_type(const char* path,unsigned& type){
    uint32_t value;
    if(!battery_acpi::package(uacpi_namespace_root(),path,&value,1)||value>7)return false;
    type=value;
    return true;
}

static SleepBlock detect(){
    if(!battery_acpi::ready||!tsc_hz)return SleepBlock::Firmware;
    unsigned type,off,s3_type;
    {
        battery_acpi::EcOwnership ownership;
        if(!sleep_type("\\_S1",type)){
            if(sleep_type("\\_S3",s3_type))return SleepBlock::NeedsS3;
            return SleepBlock::Firmware;
        }
        if(sleep_type("\\_S5",off)&&off==type)return SleepBlock::Registers;
    }
    if(g_smp_online_cpus!=1)return SleepBlock::MultipleCpus;
    if(g_gpu_ready)return SleepBlock::Graphics;
    acpi_fadt* fadt=nullptr;
    if(uacpi_table_fadt(&fadt)!=UACPI_STATUS_OK||!fadt||
       (fadt->flags&(ACPI_HW_REDUCED_ACPI|ACPI_PWR_BUTTON))||
       fadt->pm1b_evt_blk||fadt->pm1b_cnt_blk||fadt->x_pm1b_evt_blk.address||fadt->x_pm1b_cnt_blk.address||
       fadt->pm1_evt_len!=4||fadt->pm1_cnt_len!=2)return SleepBlock::Registers;
    auto port=[](const acpi_gas& gas,uint32_t legacy,unsigned length)->uint16_t{
        uint64_t address=gas.address?gas.address:legacy;
        if(!address||address>0x10000u-length)return 0;
        if(gas.address&&(gas.address_space_id!=ACPI_AS_ID_SYS_IO||gas.register_bit_offset||
                         gas.register_bit_width<length*8))return 0;
        return (uint16_t)address;
    };
    uint16_t event=port(fadt->x_pm1a_evt_blk,fadt->pm1a_evt_blk,4);
    uint16_t control=port(fadt->x_pm1a_cnt_blk,fadt->pm1a_cnt_blk,2);
    if(!event||!control||!(event+4<=control||control+2<=event)||
       !(inw_acpi(control)&ACPI_PM1_CNT_SCI_EN_MASK))return SleepBlock::Registers;
    registers={event,control,type};
    return SleepBlock::None;
}

static bool method(const char* path,unsigned state=1){
    uacpi_object* arg=uacpi_object_create_integer(state);
    if(!arg)return false;
    uacpi_object_array args{&arg,1};
    auto result=uacpi_execute(uacpi_namespace_root(),path,&args);
    uacpi_object_unref(arg);
    return result==UACPI_STATUS_OK||result==UACPI_STATUS_NOT_FOUND;
}

static bool flush_storage(){
    if(vfs_root&&vfs_root->ops->sync&&vfs_root->ops->sync(vfs_root)!=0)return false;
    for(unsigned i=0;i<vfs_mount_count;++i){
        auto* node=vfs_mounts[i].root;
        if(node&&node->ops->sync&&node->ops->sync(node)!=0)return false;
    }
    return true;
}

static void sleep(){
    if(!g_sleep_available||!registers.event||g_gpu_ready)return;
    ethernet::SleepNetwork network;
    battery_acpi::EcOwnership ownership;
    storage_guard storage;
    // Sync without unmounting the filesystems, and block competing writers
    // until firmware returns control to this task.
    if(!flush_storage()){
        print((char*)"[sleep] Storage could not sync. Sleep cancelled.");
        return;
    }
    if(!method("\\_PTS")){
        print((char*)"[sleep] Firmware preparation failed. Sleep cancelled.");
        return;
    }
    if(!network.park()){print((char*)"[sleep] Network could not stop. Sleep cancelled.");return;}
    bool woke;
    {
        TtyIrqGuard guard;
        uint64_t started=rdtsc_val();
        woke=enter(registers,inw_acpi,outw_acpi,[]{asm volatile("wbinvd" ::: "memory");},[&]{
            asm volatile("pause");
            return rdtsc_val()-started>=tsc_hz*2;
        });
    }
    bool restored=method("\\_WAK");
    {
        TtyIrqGuard guard;
        if(!woke||!restored){g_sleep_available=false;g_sleep_block=SleepBlock::WakeFailed;}
        wm_dirty_add(0,fb->width-1,0,fb->height-1);
        g_needs_refresh=true;
    }
    print((char*)(!woke?"[sleep] Firmware did not report wake; further sleep is unavailable."
                       :restored?"[sleep] Resumed from ACPI S1.":"[sleep] Firmware wake method failed."));
}
}

#endif
