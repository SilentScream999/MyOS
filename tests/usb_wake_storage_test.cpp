#include <cassert>
#include <cstdint>
#include <vector>
#include "src/drivers/usb_wake_retry.h"
#include "src/drivers/power_diagnostics.h"
constexpr unsigned USB_DISK_LIMIT=4;
struct XHCIController {uint32_t ports[32]{};};
static XHCIController xhci_hc[1];
struct USBDevice {
    XHCIController* hc=&xhci_hc[0];
    USBDevice* parent_hub=nullptr;
    unsigned root_port_num=0;
    bool is_hub=false;
    unsigned vendor_id=0,product_id=0;
};
struct Storage {USBDevice* dev;struct {bool online;} disk;};
struct Identity {bool online;unsigned vendor,product;};
static Storage usb_disks[8];
static Identity sleep_disks[USB_DISK_LIMIT];
static USBDevice* usb_root_devices[1][32];
static struct {bool replacement;} usb_root_changes[1][32];
static unsigned usb_disk_count,usb_disk_limit=8,ready_on,tries;
static uint64_t now;
static USBDevice boot,kingston,replacement;
static std::vector<unsigned> reset_ports;
static uint64_t _usb_rdtsc(){return now;}
static uint64_t _usb_tsc_hz(){return 1000;}
static volatile uint32_t* usb_root_portsc(XHCIController* hc,unsigned port){return &hc->ports[port];}
static bool wake_disk_location(Storage& disk,const Identity& id){
    return disk.disk.online&&disk.dev->vendor_id==id.vendor&&disk.dev->product_id==id.product;
}
static void usb_root_detach(XHCIController*,unsigned port){
    assert(port==2); // The working boot disk on port 16 must never be reset.
    reset_ports.push_back(port);usb_root_devices[0][port]=nullptr;
}
static void usb_root_enumerate(XHCIController*,unsigned port,bool reset){
    assert(port==2&&reset);
    if(++tries!=ready_on)return;
    usb_root_devices[0][port]=&kingston;
    usb_disks[usb_disk_count++]={&kingston,{true}};
}
namespace thinkpad_audio {static void log_hex(const char*,uint64_t){}}
template<class Ready> static void usb_wait_for_storage(Ready ready,unsigned timeout){
    for(now=0;now<=timeout;now+=25)if(ready())return;
}
#include "../.storage-test/usb_wake_storage_under_test.h"
static void setup(){
    now=tries=0;reset_ports.clear();
    boot={&xhci_hc[0],nullptr,16,false,0x1f75,0x0917};
    kingston={&xhci_hc[0],nullptr,3,false,0x0951,0x1666};
    replacement={&xhci_hc[0],nullptr,3,false,0x1234,0x5678};
    usb_disks[0]={&boot,{true}};usb_disks[1]={&kingston,{true}};
    sleep_disks[0]={true,boot.vendor_id,boot.product_id};
    sleep_disks[1]={true,kingston.vendor_id,kingston.product_id};
    usb_disks[2]={&boot,{true}};usb_disk_count=3;
    usb_root_devices[0][2]=nullptr;xhci_hc[0].ports[2]=1;
}
int main(){
    setup();ready_on=2;settle_wake_storage(2);
    assert(tries==2&&usb_disk_count==4&&now>=1750&&now<3000);
    assert(reset_ports.size()==2); // The previous one-retry code fails here.
    setup();ready_on=99;settle_wake_storage(2);
    assert(tries==3&&usb_disk_count==3&&reset_ports.size()==3&&now<=5025);
    setup();usb_root_devices[0][2]=&replacement;settle_wake_storage(2);
    assert(!tries&&reset_ports.empty()); // Never reset a different live device.
    setup();xhci_hc[0].ports[2]=0;settle_wake_storage(2);
    assert(!tries&&reset_ports.empty()); // Physically disconnected stays offline.
}
