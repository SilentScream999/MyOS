#ifndef WYZAR_IWL8265_BOOT_H
#define WYZAR_IWL8265_BOOT_H
#include "iwl8265_probe.h"
#include "iwl8265_firmware.h"
// 8000-family bootstrap protocol adapted from FreeBSD 14.2 iwm's BSD/ISC
// implementation. See third_party/iwl8265/DRIVER-NOTICES.txt. This checkpoint
// boots INIT, observes ALIVE, then stops; it sends no scan/association commands.
namespace net::iwl8265::fw {
constexpr unsigned chunk_bytes=0x20000,rx_count=256;
constexpr unsigned rx_descriptors=chunk_bytes,rx_status=rx_descriptors+4096,keep_warm=rx_status+4096;
constexpr unsigned tx_descriptors=keep_warm+4096,tx_ring_bytes=32768,tx_count=31;
constexpr unsigned rx_buffers=tx_descriptors+tx_count*tx_ring_bytes;
constexpr unsigned dma_bytes=rx_buffers+rx_count*4096,dma_pages=dma_bytes/4096;
static_assert(dma_bytes%4096==0&&rx_buffers%4096==0);
enum BootError : unsigned {boot_ok,bad_firmware,bad_pci,bad_dma,mmio_lost,nic_timeout,
    wake_timeout,radio_blocked,wrong_silicon,rx_stop_timeout,dma_timeout,firmware_fault,
    alive_timeout,bad_notification,alive_rejected,stop_failed,total_timeout,
    command_timeout,command_rejected,nvm_reply,nvm_limit,nvm_invalid,scheduler_invalid,
    calibration_timeout,calibration_invalid,runtime_metadata,regulatory_invalid,scan_invalid,scan_timeout,scan_failed,
    association_target,association_cancelled,association_transmit,association_rejected,association_timeout,wireless_data_timeout,wireless_rekey,peer_deauthenticated,peer_disassociated,live_tx_timeout,beacon_timeout,country_mismatch,auth_declined};
enum BootStage : unsigned {idle,queued,validating,preparing,cpu1,cpu2,alive_wait,passed,failed,stopping,command_queue,paging_setup,nvm_read,
    calibration_start,calibration_wait,operational_start,calibration_replay,regulatory_setup,scan_setup,scan_wait,association_setup,association_auth,association_wait,wireless_data_setup,wireless_data_wait};
struct BootResult {
    unsigned stage=idle,last_stage=idle,error=boot_ok,section=0,chunks=0,loaded=0;
    uint32_t interrupt=0,fh_interrupt=0,hw_revision=0,silicon=0;
    bool alive=false,dma_exposed=false,dma_disabled=false;
    Alive notification{};
    bool safe_to_retry()const{return dma_disabled||(!dma_exposed&&error!=stop_failed);}
};
inline const char* boot_error_text(unsigned error){
    const char* names[]={"none","firmware container rejected","PCI identity/configuration changed",
        "DMA memory/address unavailable","device/MMIO unavailable","NIC ownership timed out",
        "MAC access timed out","hardware radio switch is blocked","unverified silicon revision",
        "RX channel did not stop","firmware DMA chunk timed out","firmware/hardware error",
        "firmware ALIVE timed out","malformed firmware notification","firmware rejected initialization",
        "DMA disable could not be verified","total bootstrap deadline exceeded",
        "firmware command timed out","firmware command rejected","invalid NVM response",
        "NVM section/aggregate bound exceeded","NVM configuration incomplete or invalid","invalid scheduler configuration",
        "INIT calibration timed out","invalid or incomplete calibration data","unsupported operational firmware metadata","invalid regulatory response",
        "invalid scan protocol data","passive scan timed out","passive scan failed or was aborted",
        "no compatible permitted association target","association cancelled or owner exited","frame transmission failed","AP rejected authentication or association","association response timed out","encrypted DHCP/gateway check timed out","rekey unsupported during bounded trial",
        "received deauthentication","received disassociation","encrypted TX completion timed out","connected beacon timeout","Wi-Fi country differs from CA","AP declined authentication (37)"};
    return error<sizeof(names)/sizeof(names[0])?names[error]:"unknown";
}
// S3 may leave the controller in D3 or clear its BAR. Reclaim only the
// boot-reserved mapping for the verified function, before publishing any DMA.
template<class Pci,class Io> bool resume_pci(const NetworkDevice& device,Pci& pci,Io& io){
    uint64_t address=0;
    auto identity=[&](){return pci.r32(0)==0x24fd8086&&pci.r32(8)==0x02800088&&pci.r32(0x2c)==0x11308086;};
    if(!matches(device)||!bar_address(device,address)||(device.header_type&127)||
       (device.flags&NET_DEVICE_CAP_INVALID)||!identity())return false;
    auto disable=[&](){
        pci.w16(4,(pci.r16(4)|0x400u)&~7u);
        return (pci.r16(4)&0x407u)==0x400u;
    };
    if(!disable())return false;
    if(device.pm_cap){
        unsigned reg=device.pm_cap+4;
        uint16_t pm=pci.r16(reg);
        if(pm==0xffff)return false;
        if(pm&3){
            pci.w16(reg,pm&~0x8003u);
            for(unsigned i=0;i<12;++i)io.sleep_tick();
            if(!identity()||(pci.r16(reg)&3)||!disable())return false;
        }
    }
    bool wide=(device.bars[0]&6)==4;
    if(pci.r32(0x10)!=device.bars[0]||(wide&&pci.r32(0x14)!=device.bars[1])){
        // Never overwrite a different, assigned resource.
        if((pci.r32(0x10)&~15u)||(wide&&pci.r32(0x14)))return false;
        if(wide)pci.w32(0x14,device.bars[1]);
        pci.w32(0x10,device.bars[0]);
    }
    return identity()&&pci.r32(0x10)==device.bars[0]&&(!wide||pci.r32(0x14)==device.bars[1]);
}
template<class Pci,class Io> struct Bootstrap {
    Pci& pci;Io& io;const NetworkDevice& device;const Image& image;uint8_t* memory;uint64_t physical;
    BootResult result{};uint64_t began=0;unsigned deadline_us=10000000;bool touched=false,mapped=false,reset_owned=false;
    bool enforce_radio=false;
    uint16_t original_command=0,msi=0,msix=0;unsigned rx_current=0;
    Bootstrap(Pci& p,Io& access,const NetworkDevice& d,const Image& fw,uint8_t* data,uint64_t address):
        pci(p),io(access),device(d),image(fw),memory(data),physical(address){}
    bool error(unsigned value){if(!result.error){result.error=value;result.last_stage=result.stage;}return false;}
    bool deadline(){return io.now_us()-began<=deadline_us?true:error(total_timeout);}
    bool read(unsigned reg,uint32_t& value){value=io.read(reg);return value!=0xffffffffu?true:error(mmio_lost);}
    bool update(unsigned reg,uint32_t clear,uint32_t set){uint32_t value;
        if(!read(reg,value))return false;io.write(reg,(value&~clear)|set);return true;}
    bool wait(unsigned reg,uint32_t mask,uint32_t expected,unsigned usec,unsigned reason){
        for(unsigned elapsed=0;;elapsed+=10){uint32_t value;
            if(!deadline()||!read(reg,value))return false;
            if((value&mask)==expected)return true;
            if(elapsed>=usec)return error(reason);io.delay_us(10);
        }
    }
    bool lock_mac(){
        return update(gp,0,access_request)&&(io.delay_us(2),true)&&
            wait(gp,clock_ready|going_to_sleep,clock_ready,15000,wake_timeout);
    }
    uint32_t prph_read(unsigned reg){io.write(0x448,(reg&0xfffff)|(3u<<24));io.publish();return io.read(0x450);}
    void prph_write(unsigned reg,uint32_t value){io.write(0x444,(reg&0xfffff)|(3u<<24));io.publish();io.write(0x44c,value);}
    bool prph_update(unsigned reg,uint32_t clear,uint32_t set){uint32_t value=prph_read(reg);
        if(value==0xffffffffu)return error(mmio_lost);prph_write(reg,(value&~clear)|set);return true;}
    bool events(){
        if(!read(8,result.interrupt)||!read(0x10,result.fh_interrupt))return false;
        if(enforce_radio){uint32_t value;if(!read(gp,value))return false;if(!(value&radio_enabled))return error(radio_blocked);}
        if((result.interrupt&((1u<<29)|(1u<<25)))||(result.fh_interrupt&0x80000000u))return error(firmware_fault);
        return true;
    }
    bool prepare(){
        result.stage=preparing;uint64_t address;
        if(!matches(device)||!bar_address(device,address)||address>0x000fffffffffe000ull||
           (device.header_type&127)||(device.flags&NET_DEVICE_CAP_INVALID)||pci.r32(0)!=0x24fd8086||
           pci.r32(0x2c)!=0x11308086||pci.r32(8)!=0x02800088||pci.r32(0x10)!=device.bars[0]||
           ((device.bars[0]&6)==4&&pci.r32(0x14)!=device.bars[1])||
           (device.pm_cap&&(pci.r16(device.pm_cap+4)&3)))return error(bad_pci);
        if(!memory||!physical||(physical&4095)||physical>((1ull<<36)-dma_bytes))return error(bad_dma);
        for(unsigned i=0;i<dma_bytes;++i)memory[i]=0;
        for(unsigned i=0;i<rx_count;++i){uint32_t value=(uint32_t)((physical+rx_buffers+i*4096)>>8);
            for(unsigned n=0;n<4;++n)memory[rx_descriptors+i*4+n]=(uint8_t)(value>>(n*8));}
        io.publish();original_command=pci.r16(4);
        msi=device.msi_cap?pci.r16(device.msi_cap+2):0;msix=device.msix_cap?pci.r16(device.msix_cap+2):0;
        touched=true;pci.w16(4,(original_command|0x402u)&~4u);
        if(device.msi_cap)pci.w16(device.msi_cap+2,msi&~1u);
        if(device.msix_cap)pci.w16(device.msix_cap+2,(msix&~0x8000u)|0x4000u);
        if((pci.r16(4)&0x406u)!=0x402u||(device.msi_cap&&(pci.r16(device.msi_cap+2)&1))||
           (device.msix_cap&&(pci.r16(device.msix_cap+2)&0x8000)))return error(bad_pci);
        if(!io.map(address))return error(mmio_lost);mapped=true;
        if(!read(hw_rev,result.hw_revision)||!read(gp,result.interrupt))return false;
        if(result.hw_revision!=0x230)return error(wrong_silicon);
        if(!(result.interrupt&radio_enabled))return error(radio_blocked);
        io.write(0x0c,0);
        if(!update(hw_if,0,nic_ready)||!wait(hw_if,nic_ready,nic_ready,50,nic_timeout))return false;
        // OS_ALIVE and a full reset belong to this opt-in bootstrap, not the
        // reversible boot probe. No original running state is promised here.
        if(!update(0x88,0,0x20))return false;reset_owned=true;io.write(reset,0x80);io.delay_us(5000);
        if(!update(0x100,0,0x00800000)||!update(0x240,0,0xffff0000)||!update(hw_if,0,0x80000))return false;
        // Match the device's PCIe L1 setting without changing PCIe policy.
        bool l1=device.pcie_cap&&(pci.r16(device.pcie_cap+0x10)&2);
        if(!update(0x3c,2,l1?2:0)||!update(gp,0,init_done)||
           !wait(gp,clock_ready,clock_ready,25000,wake_timeout)||!lock_mac())return false;
        if(!prph_update(0xa03030,0,0x80000000))return false;
        result.silicon=prph_read(0xa200b0);if(result.silicon==0xffffffffu)return error(mmio_lost);
        uint32_t revision=(result.hw_revision&0xfff0)|((result.hw_revision&3)<<2);
        if(((result.silicon>>24)&15)==3)revision=(revision&~12u)|8u; // C step.
        unsigned radio_type=image.phy&3,radio_step=(image.phy>>2)&3,radio_dash=(image.phy>>4)&3;
        if(!update(hw_if,0xfc0f,(revision&15)|(radio_type<<10)|(radio_step<<14)|(radio_dash<<12)|0x300))return false;
        io.write(0x1c00,0);if(!wait(0x1c44,0x01000000,0x01000000,10000,rx_stop_timeout))return false;
        io.write(0x1c08,0);io.write(0x1c10,0);io.write(0x1bcc,0);io.write(0x1bc8,0);
        io.write(0x1bc4,(uint32_t)((physical+rx_descriptors)>>8));
        io.write(0x1bc0,(uint32_t)((physical+rx_status)>>4));
        result.dma_exposed=true;
        prph_write(0xa02c10,0);io.write(0x197c,(uint32_t)((physical+keep_warm)>>4));
        for(unsigned q=0;q<tx_count;++q){unsigned reg=q<16?0x19d0+q*4:q<20?0x1bf0+(q-16)*4:0x1b20+(q-20)*4;
            io.write(reg,(uint32_t)((physical+tx_descriptors+q*tx_ring_bytes)>>8));}
        if(!prph_update(0xa02da8,0,0x40001)||!update(0xa8,0,0x800fffff))return false;
        io.publish();pci.w16(4,pci.r16(4)|6u);if((pci.r16(4)&6)!=6)return error(bad_pci);
        io.write(0x1c00,0x80801114); // enabled, host IRQ destination, 4 KiB, 256 entries, timeout 0x11.
        io.write(0x1bc8,8);io.write(8,0xffffffff);io.write(0x10,0xffffffff);
        io.write(0x5c,6);io.write(0x5c,2);io.write(0x5c,2);
        io.write(0x0c,(1u<<27)|(1u<<29)|(1u<<25)|(1u<<31)|(1u<<3));
        prph_write(0x300c,0x01000000);return true;
    }
    bool load_section(const Section& section){
        for(unsigned offset=0;offset<section.size;){
            if(!deadline())return false;
            unsigned size=section.size-offset;if(size>chunk_bytes)size=chunk_bytes;
            uint32_t destination=section.address+offset;
            for(unsigned i=0;i<size;++i)memory[i]=section.data[offset+i];io.publish();
            bool extended=destination>=0x40000&&destination<=0x57fff;
            if(!prph_update(0xa01ff8,1,extended?1:0))return false;
            io.write(8,1u<<27);io.write(0x10,3);
            io.write(0x1e20,0);io.write(0x19c8,destination);
            io.write(0x1948,(uint32_t)physical);io.write(0x194c,(uint32_t)((physical>>32)<<28)|size);
            io.write(0x1e28,(1u<<20)|(1u<<12)|3);io.write(0x1e20,0x80100000);
            bool done=false;
            uint64_t started=io.now_us();
            for(unsigned elapsed=0;elapsed<1000000&&io.now_us()-started<1000000;elapsed+=50){
                if(!deadline()||!events())return false;
                if((result.interrupt&(1u<<27))||(result.fh_interrupt&3)){done=true;break;}
                if(elapsed<100)io.delay_us(50);else io.sleep_tick();
            }
            io.write(0x1e20,0);if(!prph_update(0xa01ff8,1,0))return false;
            if(!done)return error(dma_timeout);
            io.write(8,1u<<27);io.write(0x10,3);++result.chunks;result.loaded+=size;offset+=size;
        }return true;
    }
    bool load_cpu(unsigned begin,unsigned end,unsigned cpu){
        result.stage=cpu==1?cpu1:cpu2;uint32_t section_bits=1;
        for(unsigned i=begin;i<end;++i){result.section=i;
            if(!load_section(image.init[i]))return false;
            uint32_t status;if(!read(0x1af0,status))return false;
            io.write(0x1af0,status|(section_bits<<(cpu==1?0:16)));section_bits=(section_bits<<1)|1;
        }
        io.write(0x1af0,cpu==1?0xffff:0xffffffff);return true;
    }
    bool receive_alive(){
        result.stage=alive_wait;if(!update(gp,access_request,0))return false;
        uint64_t started=io.now_us();
        for(unsigned elapsed=0;elapsed<2000000&&io.now_us()-started<2000000;elapsed+=50){
            if(!deadline()||!events())return false;io.acquire();
            unsigned producer=*(volatile uint16_t*)(memory+rx_status)&0xfff;
            if(producer>=rx_count)return error(bad_notification);
            while(rx_current!=producer){
                Alive alive{};auto found=notification(memory+rx_buffers+rx_current*4096,4096,alive);
                if(found==malformed)return error(bad_notification);
                if(found==alive_error){result.notification=alive;return error(alive_rejected);}
                if(found==alive_ok){result.notification=alive;result.alive=true;rx_current=(rx_current+1)&255;return true;}
                rx_current=(rx_current+1)&255;
            }
            io.sleep_tick();
        }return error(alive_timeout);
    }
    void stop(){
        if(!touched)return;
        if(pci.r32(0)!=0x24fd8086){result.dma_disabled=false;return;}
        pci.w16(4,(pci.r16(4)|0x400u)&~4u);
        if(device.msi_cap)pci.w16(device.msi_cap+2,pci.r16(device.msi_cap+2)&~1u);
        if(device.msix_cap)pci.w16(device.msix_cap+2,(pci.r16(device.msix_cap+2)&~0x8000u)|0x4000u);
        result.dma_disabled=!(pci.r16(4)&4)&&(!device.msi_cap||!(pci.r16(device.msi_cap+2)&1))&&
            (!device.msix_cap||!(pci.r16(device.msix_cap+2)&0x8000));
        // All published DMA pages remain quarantined until reboot, even after
        // successful shutdown. A timeout never makes DMA memory reusable.
        if(mapped&&reset_owned&&io.read(reset)!=0xffffffffu){
            io.write(0x0c,0);io.write(reset,0x80);io.delay_us(5000);
            uint32_t value=io.read(gp);if(value!=0xffffffffu)io.write(gp,value&~(init_done|access_request));
        }
        if(!result.dma_disabled){result.error=stop_failed;result.last_stage=stopping;}
    }
    bool start(){
        began=io.now_us();
        // Parser must complete before this object is called. Reject empty or
        // inconsistent plans before a register, DMA pointer or PCI write.
        if(image.major!=36||!image.cpu_split||image.cpu_split>=image.paging_split||
           image.paging_split>=image.count||image.count>max_sections){result.error=bad_firmware;result.last_stage=validating;return false;}
        return prepare()&&load_cpu(0,image.cpu_split,1)&&load_cpu(image.cpu_split+1,image.paging_split,2)&&receive_alive();
    }
    BootResult finish(bool good){
        if(good)result.last_stage=result.stage;
        stop();result.stage=good&&!result.error&&result.dma_disabled?passed:failed;return result;
    }
    BootResult run(){return finish(start());}
};
}
#endif
