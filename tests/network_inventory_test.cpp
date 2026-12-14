#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include "src/net/device_inventory.h"
#include "user/network_devices.h"
struct Config {
    std::array<uint32_t,64> words{};unsigned reads=0;
    uint32_t operator()(unsigned at){assert(!(at&3)&&at<=0xfc);assert(++reads<128);return words[at/4];}
    Config(){words[0]=0x816810ec;words[8/4]=0x0200000c;words[4/4]=0x00100000;words[0x2c/4]=0xabcd17aa;words[0x3c/4]=0x010b;
        words[0x10/4]=0xc001;words[0x14/4]=0xf0000004;words[0x18/4]=1;words[0x1c/4]=0xd0000008;
        words[0x34/4]=0x40;words[0x40/4]=0x5001;words[0x44/4]=3;
        words[0x50/4]=0x01817005;words[0x70/4]=0x80038011;words[0x80/4]=0x00020010;words[0x90/4]=0x20410000;
    }
};
static net::DeviceInventory inventory;
static int64_t read_query(NetworkDeviceQuery* q){inventory.query(*q);return q->index<q->count?1:0;}
int main(){
    static_assert(sizeof(NetworkAdapterInfo)==64&&sizeof(NetworkRuntimeInfo)==80);
    Config config;const auto original=config.words;
    int index=inventory.capture(2,3,4,1,[&](unsigned at){return config(at);});assert(index==0&&config.words==original);
    const auto& d=inventory.devices[0];assert(d.vendor_id==0x10ec&&d.device_id==0x8168&&d.revision==12&&d.subsystem_vendor==0x17aa&&d.subsystem_device==0xabcd);
    assert(d.segment==2&&d.bus==3&&d.slot==4&&d.function==1&&d.driver==NET_BACKEND_NONE&&!d.flags);
    assert(d.pm_cap==0x40&&d.pm_state==3&&d.pm_control==3&&d.msi_cap==0x50&&d.msi_control==0x181&&d.msix_cap==0x70&&d.msix_control==0x8003&&d.pcie_cap==0x80&&d.pcie_link_status==0x2041);
    assert(d.interrupt_line==11&&d.interrupt_pin==1&&d.bars[0]==0xc001&&d.bars[2]==1);
    char report[NET_DEVICE_REPORT_CAPACITY];int bytes=net_device_report(report,sizeof(report),read_query);assert(bytes>0);
    assert(strstr(report,"0002:03:04.1 Ethernet")&&strstr(report,"SUBSYS_abcd17aa&REV_0c")&&strstr(report,"unbound")&&strstr(report,"MMIO64 base 00000001f0000000"));
    assert(!strstr(report,"BAR2 raw"));
    NetworkAdapterInfo adapter{};adapter.version=NET_ADAPTER_VERSION;adapter.backend=NET_BACKEND_RTL8168;adapter.state=NET_ADAPTER_UNSUPPORTED;adapter.xid=0x541;adapter.error=2;
    int combined=net_device_adapter_append(report,sizeof(report),(unsigned)bytes,&adapter);
    assert(combined>bytes&&strstr(report,"XID 541")&&strstr(report,"unsupported MAC/XID"));
    assert(net_device_adapter_append(report,(unsigned)combined,0,&adapter)>0);
    assert(net_device_adapter_append(report,1,0,&adapter)==-2&&report[0]==0);
    NetworkRuntimeInfo runtime{};runtime.version=NET_RUNTIME_VERSION;runtime.interrupt_mode=NET_IRQ_MSI;runtime.interrupts=UINT64_MAX;
    assert(net_device_runtime_append(report,sizeof(report),0,&runtime)>0&&strstr(report,"Runtime service: MSI")&&strstr(report,"18446744073709551615"));
    assert(net_device_runtime_append(report,1,0,&runtime)==-2&&report[0]==0);
    bytes=net_device_report(report,sizeof(report),read_query);assert(bytes>0);
    for(unsigned size=0;size<100;++size){char short_report[101];memset(short_report,0x5a,sizeof(short_report));
        assert(net_device_report(short_report,size,read_query)==-2);assert((unsigned char)short_report[size]==0x5a);if(size)assert(short_report[size-1]==0);}
    assert(inventory.capture(2,3,4,1,[&](unsigned at){config.reads=0;return config(at);})==0&&inventory.count==1);
    for(unsigned i=1;i<NET_DEVICE_MAX;++i){config.reads=0;assert(inventory.capture(2,3,(uint8_t)(4+i),1,[&](unsigned at){return config(at);})==(int)i);}
    config.reads=0;assert(inventory.capture(2,4,1,0,[&](unsigned at){return config(at);})==-1&&inventory.truncated&&inventory.count==NET_DEVICE_MAX);
    bytes=net_device_report(report,sizeof(report),read_query);assert(bytes>0&&strstr(report,"Inventory truncated"));
    NetworkDeviceQuery q{};q.version=NET_DEVICE_VERSION;q.index=100;q.device.vendor_id=123;inventory.query(q);assert(q.count==16&&q.flags==NET_DEVICES_TRUNCATED&&!q.device.vendor_id);
    for(unsigned pointer=0;pointer<256;++pointer){net::DeviceInventory local;Config c;c.words[0x34/4]=pointer;
        assert(local.capture(0,0,0,0,[&](unsigned at){return c(at);})==0);}
    net::DeviceInventory local;Config c;c.words[0x40/4]=0x4009;local.capture(0,0,0,0,[&](unsigned at){return c(at);});assert(local.devices[0].flags&NET_DEVICE_CAP_INVALID);
    local={};c=Config();c.words[0x34/4]=0xfc;c.words[0xfc/4]=1;local.capture(0,0,0,0,[&](unsigned at){return c(at);});assert(local.devices[0].flags&NET_DEVICE_CAP_INVALID);
    local={};c=Config();c.words[4/4]=0;local.capture(0,0,0,0,[&](unsigned at){return c(at);});assert(!local.devices[0].pm_cap&&local.devices[0].pm_state==255&&!local.devices[0].flags);
    local={};c=Config();c.words[8/4]=0x02800001;local.capture(0,0,0,0,[&](unsigned at){return c(at);});assert(local.devices[0].subclass==0x80);
    local={};c=Config();c.words[0]=0xffffffff;assert(local.capture(0,0,0,0,[&](unsigned at){return c(at);})==-1&&!local.count);
    local={};c=Config();c.words[8/4]=0x03000001;assert(local.capture(0,0,0,0,[&](unsigned at){return c(at);})==-1&&!local.count);
    inventory={};assert(net_device_report(report,sizeof(report),read_query)>0&&strstr(report,"No PCI network controllers"));
    puts("PASS: read-only PCI network inventory, unsupported/WLAN identities, BAR pairs, bounded capability walks, invalid pointers/cycles, truncation and report bounds");
}
