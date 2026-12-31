// Included inside Settings' private namespace. Existing APIs provide live
// topology, graphics, display, and root-volume capacity.
static SystemAbout about_system{};
static CpuTopology about_topology{};
static GpuSnapshot about_gpu{};
static fs_info about_disk{};
static bool about_system_ok=false,about_topology_ok=false,about_gpu_ok=false,about_display_ok=false,about_disk_ok=false;
static bool about_force=true;
static uint64_t about_next=0,about_hardware_next=0;
static unsigned about_width=0,about_height=0;
static char about_note[96]{};
static int about_focus=-1;
static void about_append(char* dst,unsigned cap,const char* text){
    unsigned pos=native_length(dst);while(*text&&pos+1<cap)dst[pos++]=*text++;dst[pos]=0;
}
static void about_num(char* dst,unsigned cap,uint64_t n){char num[24];native_number(n,num);about_append(dst,cap,num);}
static void about_bytes(char* dst,unsigned cap,uint64_t bytes){
    uint64_t unit=1024*1024;const char* suffix=" MiB";
    if(bytes>=1024ull*1024*1024){unit=1024ull*1024*1024;suffix=" GiB";}
    about_num(dst,cap,bytes/unit);
    if(unit>1024*1024){about_append(dst,cap,".");about_num(dst,cap,(bytes%unit)*10/unit);}
    about_append(dst,cap,suffix);
}
static bool about_refresh(){
    uint64_t now=native_call(SYS_PLATFORM_CLOCK,PLATFORM_CLOCK_MONOTONIC_MS);
    if(!about_force&&now!=UINT64_MAX&&now<about_next)return false;
    bool all=about_force||now==UINT64_MAX||now>=about_hardware_next;
    about_force=false;about_next=now+1000;
    SystemAbout s{};
    about_system_ok=(int64_t)native_call(SYS_SYSTEM_ABOUT,(uint64_t)&s,sizeof(s))==0&&s.version==SYSTEM_ABOUT_VERSION;
    about_system=s;
    if(all){
        about_hardware_next=now+5000;
        CpuTopology t{};GpuSnapshot g{};DesktopInfo d{};fs_info f{};
        about_topology_ok=(int64_t)native_call(227,(uint64_t)&t)==0&&t.count&&t.count<=32&&t.core_count<=t.count;
        about_gpu_ok=(int64_t)native_call(228,(uint64_t)&g,sizeof(g))==0;
        about_display_ok=native_desktop_info(window,d)&&d.width&&d.height;
        about_disk_ok=(int64_t)native_call(137,(uint64_t)"/",(uint64_t)&f)==0&&f.total_bytes>=f.free_bytes&&f.total_bytes;
        about_topology=t;about_gpu=g;about_disk=f;about_width=d.width;about_height=d.height;
    }
    return true;
}
enum AboutField { AB_CPU,AB_TOPO,AB_RAM,AB_GPU,AB_DRIVER,AB_DISPLAY,AB_STORAGE,AB_BOOT,AB_UPTIME,AB_FIELD_COUNT };
static const char* about_labels[]={"Processor","CPU topology","Usable RAM","Graphics","Acceleration / VRAM","Display","System storage","Boot mode","Uptime"};
static void about_value(AboutField field,char* out,unsigned cap){
    out[0]=0;
    switch(field){
    case AB_CPU:about_append(out,cap,about_system_ok&&about_system.cpu[0]?about_system.cpu:"Unavailable");break;
    case AB_TOPO:
        if(about_topology_ok){
            if(about_topology.complete&&about_topology.core_count){about_num(out,cap,about_topology.core_count);about_append(out,cap,about_topology.core_count==1?" core / ":" cores / ");}
            about_num(out,cap,about_topology.count);about_append(out,cap,about_topology.count==1?" thread online":" threads online");
        }break;
    case AB_RAM:if(about_system_ok&&about_system.usable_ram_bytes)about_bytes(out,cap,about_system.usable_ram_bytes);break;
    case AB_GPU:
        if(about_gpu_ok){
            uint32_t id=about_gpu.info.device;
            const char* name=id==GPU_RTX5080?"NVIDIA GeForce RTX 5080":id==0x5916||id==0x5921?"Intel HD Graphics 620":id==0x5912||id==0x591b?"Intel HD Graphics 630":nullptr;
            if(name)about_append(out,cap,name);
            else if(id){char hex[]="0000";for(unsigned i=0;i<4;++i)hex[i]="0123456789ABCDEF"[(id>>(12-4*i))&15];about_append(out,cap,"Graphics PCI ID ");about_append(out,cap,hex);}
            else about_append(out,cap,"Firmware framebuffer");
        }break;
    case AB_DRIVER:
        if(about_gpu_ok){
            about_append(out,cap,about_gpu.info.accelerated?(about_gpu.info.device==GPU_RTX5080?"NVIDIA accelerated":"Intel accelerated"):"Software rendering");
            if(about_gpu.display.video_mib){about_append(out,cap," / ");about_bytes(out,cap,uint64_t(about_gpu.display.video_mib)*1024*1024);}
            else if(about_gpu.info.device&&about_gpu.info.device!=GPU_RTX5080)about_append(out,cap," / shared");
        }break;
    case AB_DISPLAY:if(about_display_ok){about_num(out,cap,about_width);about_append(out,cap," x ");about_num(out,cap,about_height);}break;
    case AB_STORAGE:if(about_disk_ok){about_bytes(out,cap,about_disk.free_bytes);about_append(out,cap," free / ");about_bytes(out,cap,about_disk.total_bytes);}break;
    case AB_BOOT:
        if(about_system_ok){const char* mode=about_system.firmware==ABOUT_FW_BIOS?"Legacy BIOS":about_system.firmware==ABOUT_FW_UEFI32?"UEFI (32-bit)":about_system.firmware==ABOUT_FW_UEFI64?"UEFI (64-bit)":"Unknown";about_append(out,cap,mode);}break;
    case AB_UPTIME:
        if(about_system_ok){uint64_t sec=about_system.uptime_ms/1000;about_num(out,cap,sec/3600);about_append(out,cap,"h ");about_num(out,cap,sec/60%60);about_append(out,cap,"m ");about_num(out,cap,sec%60);about_append(out,cap,"s");}break;
    default:break;
    }
    if(!out[0])about_append(out,cap,"Unavailable");
}
static void about_build_line(char* out,unsigned cap){
    out[0]=0;about_append(out,cap,"Build: ");
    about_append(out,cap,about_system_ok&&about_system.build[0]?about_system.build:"Unavailable");
    about_append(out,cap,"  |  ABI ");if(about_system_ok)about_num(out,cap,about_system.abi);else about_append(out,cap,"?");
}
static void about_copy(){
    char report[1536]="WyzarOS - Development channel (x86-64)\n";
    char val[128];about_build_line(val,sizeof(val));about_append(report,sizeof(report),val);about_append(report,sizeof(report),"\n");
    for(unsigned i=0;i<AB_FIELD_COUNT;++i){about_value((AboutField)i,val,sizeof(val));about_append(report,sizeof(report),about_labels[i]);about_append(report,sizeof(report),": ");about_append(report,sizeof(report),val);about_append(report,sizeof(report),"\n");}
    native_copy(about_note,sizeof(about_note),native_clipboard_set(report,native_length(report))?"System information copied.":"Could not copy system information.");
    dirty=true;
}
static void about_action(int n){
    about_focus=n;
    if(n==0)about_copy();
    else if(n==1){
        file_info info{};
        if(sys_stat("/share/about-notices.txt",&info)!=0||info.type!=1)
            native_copy(about_note,sizeof(about_note),"Component notices are not installed.");
        else native_copy(about_note,sizeof(about_note),(int64_t)native_call(216,(uint64_t)"/bin/notepad.wiz",(uint64_t)"/share/about-notices.txt",0)>0?"Opened component notices.":"Could not open component notices.");
    }
    else if(n==2)native_copy(about_note,sizeof(about_note),(int64_t)native_call(216,(uint64_t)"/bin/browser.wiz",(uint64_t)"https://github.com/SilentScream999/MyOS",0)>0?"Opened project in Browser.":"Could not open Browser.");
    dirty=true;
}
static bool about_key(const NativeEvent& e){
    if((e.mods&1)&&(e.key=='c'||e.key=='C')){about_action(0);return true;}
    if(e.key==9){about_focus=about_focus<0?(e.mods&2?2:0):(about_focus+(e.mods&2?2:1))%3;dirty=true;return true;}
    if((e.key==13||e.key==' ')&&about_focus>=0){about_action(about_focus);return true;}
    return false;
}
