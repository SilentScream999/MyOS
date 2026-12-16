#ifndef WYZAR_NETWORK_DEVICES_REPORT_H
#define WYZAR_NETWORK_DEVICES_REPORT_H
#include "src/core/network_abi.h"
#define NET_DEVICE_REPORT_CAPACITY 16384u
typedef struct NetDeviceWriter {char* data;unsigned capacity,length;int full;} NetDeviceWriter;
static void net_device_text(NetDeviceWriter* w,const char* text){while(*text){if(w->length+1>=w->capacity){w->full=1;w->data[w->length]=0;return;}w->data[w->length++]=*text++;}w->data[w->length]=0;}
static void net_device_hex(NetDeviceWriter* w,uint64_t value,unsigned digits){char text[17];const char* hex="0123456789abcdef";
    for(unsigned i=0;i<digits;++i)text[i]=hex[(value>>((digits-i-1)*4))&15];text[digits]=0;net_device_text(w,text);}
static void net_device_number(NetDeviceWriter* w,uint64_t value){char text[21];unsigned n=0;do{text[n++]=(char)('0'+value%10);value/=10;}while(value);
    while(n){char part[2]={text[--n],0};net_device_text(w,part);}}
static void net_device_entry(NetDeviceWriter* w,const NetworkDevice* d){
    net_device_hex(w,d->segment,4);net_device_text(w,":");net_device_hex(w,d->bus,2);net_device_text(w,":");net_device_hex(w,d->slot,2);net_device_text(w,".");net_device_hex(w,d->function,1);
    net_device_text(w,d->subclass==0?" Ethernet\n":" Network controller\n");
    net_device_text(w,"  PCI\\VEN_");net_device_hex(w,d->vendor_id,4);net_device_text(w,"&DEV_");net_device_hex(w,d->device_id,4);
    net_device_text(w,"&SUBSYS_");net_device_hex(w,((uint32_t)d->subsystem_device<<16)|d->subsystem_vendor,8);net_device_text(w,"&REV_");net_device_hex(w,d->revision,2);
    net_device_text(w,"\n  Class ");net_device_hex(w,d->base_class,2);net_device_hex(w,d->subclass,2);net_device_hex(w,d->prog_if,2);
    net_device_text(w," header ");net_device_hex(w,d->header_type,2);net_device_text(w," command ");net_device_hex(w,d->command,4);net_device_text(w," status ");net_device_hex(w,d->status,4);
    net_device_text(w,"\n  Driver: ");net_device_text(w,d->driver==NET_BACKEND_RTL8139?"RTL8139":d->driver==NET_BACKEND_RTL8168?"RTL8168GU":d->driver==NET_BACKEND_IWL8265?"Intel 8265":"unbound");
    net_device_text(w,d->flags&NET_DEVICE_ACTIVE?" (selected)\n":" (not selected)\n");
    net_device_text(w,"  IRQ line ");net_device_number(w,d->interrupt_line);net_device_text(w," pin ");net_device_number(w,d->interrupt_pin);
    net_device_text(w,"; PM ");if(d->pm_cap){net_device_text(w,"D");net_device_number(w,d->pm_state);net_device_text(w," @");net_device_hex(w,d->pm_cap,2);
        net_device_text(w," control ");net_device_hex(w,d->pm_control,4);}else net_device_text(w,"not reported");
    net_device_text(w,"\n  MSI @");net_device_hex(w,d->msi_cap,2);net_device_text(w," control ");net_device_hex(w,d->msi_control,4);
    net_device_text(w,"; MSI-X @");net_device_hex(w,d->msix_cap,2);net_device_text(w," control ");net_device_hex(w,d->msix_control,4);
    net_device_text(w,"; PCIe @");net_device_hex(w,d->pcie_cap,2);net_device_text(w," link ");net_device_hex(w,d->pcie_link_status,4);net_device_text(w,"\n");
    if(d->flags&NET_DEVICE_CAP_INVALID)net_device_text(w,"  Capability list is malformed; remaining capabilities were not read.\n");
    for(unsigned i=0;i<6;++i){uint32_t raw=d->bars[i];if(!raw)continue;net_device_text(w,"  BAR");net_device_number(w,i);net_device_text(w," raw ");net_device_hex(w,raw,8);
        if(raw==0xffffffffu){net_device_text(w," (unassigned/invalid)\n");continue;}
        if(raw&1){net_device_text(w," I/O base ");net_device_hex(w,raw&~3u,8);}
        else if((raw&6)==4){if(i==5){net_device_text(w," (missing 64-bit BAR high word)\n");continue;}
            uint32_t high=d->bars[++i];net_device_text(w," high ");net_device_hex(w,high,8);net_device_text(w," MMIO64 base ");net_device_hex(w,((uint64_t)high<<32)|(raw&~15u),16);
        }else{net_device_text(w," MMIO base ");net_device_hex(w,raw&~15u,8);if((raw&6)==6)net_device_text(w," (reserved type)");}
        net_device_text(w,"\n");
    }net_device_text(w,"\n");
}
typedef int64_t (*NetDeviceRead)(NetworkDeviceQuery*);
static const char* net_adapter_name(unsigned backend){return backend==NET_BACKEND_RTL8139?"RTL8139":backend==NET_BACKEND_RTL8168?"RTL8168":backend==NET_BACKEND_IWL8265?"Intel 8265":"none";}
static const char* net_interrupt_name(unsigned mode){return mode==NET_IRQ_MSI?"MSI":mode==NET_IRQ_PIC?"PIC":"polling";}
static int net_device_runtime_append(char* output,unsigned capacity,unsigned length,const NetworkRuntimeInfo* info){
    if(!output||length>=capacity)return -2;if(!info||info->version!=NET_RUNTIME_VERSION)return -1;
    NetDeviceWriter writer={output,capacity,length,0};NetDeviceWriter* w=&writer;
    net_device_text(w,"Runtime service: ");net_device_text(w,net_interrupt_name(info->interrupt_mode));
    net_device_text(w,"; interrupts ");net_device_number(w,info->interrupts);net_device_text(w,"; worker wakes ");net_device_number(w,info->wakeups);
    net_device_text(w,"\n  Recoveries ");net_device_number(w,info->recoveries);net_device_text(w,"; failed attempts ");net_device_number(w,info->recovery_failures);
    net_device_text(w,"; suspend/resume ");net_device_number(w,info->suspend_count);net_device_text(w,"/");net_device_number(w,info->resume_count);
    if(info->flags&NET_RUNTIME_SUSPENDED)net_device_text(w,"; suspended");
    if(info->flags&NET_RUNTIME_RECOVERING)net_device_text(w,"; reconnecting");
    if(info->flags&NET_RUNTIME_FAILED)net_device_text(w,"; hardware stopped");
    net_device_text(w,"\n");return writer.full?-2:(int)writer.length;
}
static const char* net_adapter_state(unsigned state){
    const char* names[]={"absent","initializing","ready","failed","unsupported MAC revision"};return state<5?names[state]:"unknown";
}
static const char* net_adapter_error(unsigned error){
    const char* names[]={"none","MMIO unavailable","unsupported MAC/XID","reset timed out","FIFO handover timed out",
        "ERI access timed out","EPHY access timed out","PHY unavailable or timed out","DMA allocation/address unavailable",
        "invalid PCI configuration","invalid MAC address","device/PCI failure"};return error<12?names[error]:"unknown";
}
static int net_device_adapter_append(char* output,unsigned capacity,unsigned length,const NetworkAdapterInfo* info){
    if(!output||length>=capacity)return -2;if(!info||info->version!=NET_ADAPTER_VERSION)return -1;
    if(info->backend==NET_BACKEND_NONE)return (int)length;
    NetDeviceWriter writer={output,capacity,length,0};NetDeviceWriter* w=&writer;
    net_device_text(w,"Live adapter: ");net_device_text(w,net_adapter_name(info->backend));net_device_text(w,"; ");net_device_text(w,net_adapter_state(info->state));
    if(info->backend==NET_BACKEND_RTL8168){
        net_device_text(w,"\n  XID ");net_device_hex(w,info->xid,3);net_device_text(w,"; MAC version ");net_device_number(w,info->mac_version);
        net_device_text(w,"; PHY ID ");net_device_hex(w,info->phy_id,8);
        net_device_text(w,"\n  Initialization: ");net_device_text(w,net_adapter_error(info->error));net_device_text(w,"; timeouts ");net_device_number(w,info->timeouts);
        net_device_text(w,"; resets ");net_device_number(w,info->resets);
        net_device_text(w,"\n  RX errors/events ");net_device_number(w,info->rx_errors);net_device_text(w,"; TX error events ");net_device_number(w,info->tx_errors);
        net_device_text(w,"\n  Experimental polling backend; uses the controller's ROM PHY firmware.");
    }
    if(info->speed_mbps){net_device_text(w,"\n  Link speed ");net_device_number(w,info->speed_mbps);net_device_text(w,info->full_duplex?" Mbps, full duplex":" Mbps, half duplex");}
    net_device_text(w,"\n");return writer.full?-2:(int)writer.length;
}
// Returns byte count or -1 for unavailable/malformed ABI, -2 for a short buffer.
static int net_device_report(char* output,unsigned capacity,NetDeviceRead read){
    if(!output||!capacity)return -2;output[0]=0;NetDeviceWriter writer={output,capacity,0,0};NetworkDeviceQuery query;
    for(unsigned i=0;i<sizeof(query);++i)((volatile uint8_t*)&query)[i]=0;query.version=NET_DEVICE_VERSION;
    int64_t result=read(&query);if(result<0||query.version!=NET_DEVICE_VERSION||query.index||query.count>NET_DEVICE_MAX||result!=(query.count?1:0))return -1;
    unsigned count=query.count,flags=query.flags;
    net_device_text(&writer,"PCI network inventory v1\nConfiguration captured at discovery; BAR values are not size probes.\n\n");
    if(!count)net_device_text(&writer,"No PCI network controllers found. USB network adapters are not listed here.\n");
    for(unsigned i=0;i<count;++i){
        if(i){query.index=i;query.version=NET_DEVICE_VERSION;result=read(&query);}
        if(result!=1||query.version!=NET_DEVICE_VERSION||query.index!=i||query.count!=count)return -1;
        net_device_entry(&writer,&query.device);
    }
    if(flags&NET_DEVICES_TRUNCATED)net_device_text(&writer,"Inventory truncated at 16 controllers.\n");
    return writer.full?-2:(int)writer.length;
}
#endif
