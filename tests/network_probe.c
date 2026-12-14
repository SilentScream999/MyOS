#include <stdint.h>
#include "src/core/network_abi.h"
volatile uint32_t network_probe_result=1;
volatile uint32_t network_probe_device_count,network_probe_device_id;
static NetworkDeviceQuery device_query;
static NetworkAdapterInfo adapter_info;
static NetworkRuntimeInfo runtime_info;
static NetworkInfo info;
static NetworkRequest request;
static char response[NET_RESPONSE_MAX];
static long call(uint64_t n,uint64_t a,uint64_t b,uint64_t c){long r;__asm__ volatile("syscall":"=a"(r):"a"(n),"D"(a),"S"(b),"d"(c):"rcx","r11","memory");return r;}
static long net(unsigned action,void* p,unsigned bytes){return call(SYS_NETWORK,action,(uint64_t)p,bytes);}
static void pause_ms(unsigned ms){call(35,ms,0,0);}
static void finish(unsigned result){network_probe_result=result;for(;;)pause_ms(100);}
static void check(int condition,unsigned code){if(!condition)finish(code);}
static void check_inventory(void){
    check(net(NET_RUNTIME_GET,(void*)0xffff800000000000ull,sizeof(runtime_info))==-1,68);
    check(net(NET_RUNTIME_GET,&runtime_info,sizeof(runtime_info)-1)==-1,69);
    runtime_info.version=NET_RUNTIME_VERSION+1;
    check(net(NET_RUNTIME_GET,&runtime_info,sizeof(runtime_info))==-1,70);
    runtime_info.version=NET_RUNTIME_VERSION;
    check(net(NET_RUNTIME_GET,&runtime_info,sizeof(runtime_info))==0&&runtime_info.interrupt_mode<=NET_IRQ_MSI,71);
    check(net(NET_ADAPTER_GET,(void*)0xffff800000000000ull,sizeof(adapter_info))==-1,61);
    check(net(NET_ADAPTER_GET,&adapter_info,sizeof(adapter_info)-1)==-1,62);
    adapter_info.version=NET_ADAPTER_VERSION+1;
    check(net(NET_ADAPTER_GET,&adapter_info,sizeof(adapter_info))==-1,63);
    adapter_info.version=NET_ADAPTER_VERSION;
    check(net(NET_ADAPTER_GET,&adapter_info,sizeof(adapter_info))==0,64);
    check(adapter_info.version==NET_ADAPTER_VERSION&&adapter_info.backend==(info.available?NET_BACKEND_RTL8139:NET_BACKEND_NONE),65);
    check(adapter_info.state==(info.available?NET_ADAPTER_READY:NET_ADAPTER_ABSENT),66);
    for(unsigned i=0;i<sizeof(adapter_info.reserved);++i)check(!adapter_info.reserved[i],67);
    check(net(NET_DEVICE_GET,(void*)0xffff800000000000ull,sizeof(device_query))==-1,50);
    check(net(NET_DEVICE_GET,&device_query,sizeof(device_query)-1)==-1,51);
    device_query.version=NET_DEVICE_VERSION+1;
    check(net(NET_DEVICE_GET,&device_query,sizeof(device_query))==-1,52);
    device_query.version=NET_DEVICE_VERSION;
    long result=net(NET_DEVICE_GET,&device_query,sizeof(device_query));
    unsigned count=device_query.count;
    check(count<=NET_DEVICE_MAX&&result==(count?1:0),53);
    network_probe_device_count=count;
    int selected=0;
    for(unsigned i=0;i<count;++i){
        device_query.index=i;
        check(net(NET_DEVICE_GET,&device_query,sizeof(device_query))==1,54);
        check(device_query.version==NET_DEVICE_VERSION&&device_query.count==count&&device_query.device.base_class==2,55);
        network_probe_device_id=((uint32_t)device_query.device.device_id<<16)|device_query.device.vendor_id;
        if(device_query.device.flags&NET_DEVICE_ACTIVE){
            check(device_query.device.driver==NET_BACKEND_RTL8139&&network_probe_device_id==0x813910ec,56);++selected;
        }else check(device_query.device.driver==NET_BACKEND_NONE,57);
    }
    check(selected==(info.available?1:0),58);
    device_query.index=0xffffffffu;
    check(net(NET_DEVICE_GET,&device_query,sizeof(device_query))==0&&device_query.count==count,59);
    for(unsigned i=0;i<sizeof(device_query.device);++i)check(((uint8_t*)&device_query.device)[i]==0,60);
}
static unsigned wait_result(void){
    for(unsigned i=0;i<500;++i){check(net(NET_INFO,&info,sizeof(info))==0,20);
        if(info.state==6||info.state==7)return info.state;pause_ms(20);}
    finish(21);return 0;
}
void _start(void){
    check(net(NET_INFO,&info,sizeof(info))==0,10);
    check(net(NET_INFO,(void*)0xffff800000000000ull,sizeof(info))==-1,11);
    check(net(NET_INFO,&info,sizeof(info)-1)==-1,12);
    check_inventory();
    if(!info.available){check(net(NET_PING,&request,sizeof(request))==-3,13);check(net(NET_RESET,0,0)==-3,72);finish(0x600e);}
    check(info.link,14);
    NetworkDetails details;
    for(unsigned i=0;i<1000;++i){check(net(NET_DETAILS,&details,sizeof(details))==0,15);check(net(NET_INFO,&info,sizeof(info))==0,15);
        if(info.address&&details.dhcp_state==4)break;pause_ms(20);}
    check(details.automatic&&info.address==0x0a00020f&&details.dns_server==0x0a000203,15);
    request.destination=0x0a000202;
    request.address=0x0a00020f;request.mask=0xff00ff00;request.gateway=0x0a000202;
    check(net(NET_CONFIG,&request,sizeof(request))==-1,16);
    request.mask=0xffffff00;check(net(NET_CONFIG,&request,sizeof(request))==0,17);
    for(unsigned i=0;i<80;++i){
        check(net(NET_PING,&request,sizeof(request))==0,30);
        check(net(NET_CONFIG,&request,sizeof(request))==-2,31);
        check(wait_result()==6,32);check(net(NET_CANCEL,0,0)==0,33);
    }
    // Multiple RX/TX descriptor cycles; the large-stream test covers RX wrap.
    check(info.rx_packets>=160&&info.tx_packets>=160,34);
    request.port=TEST_TCP_PORT;request.length=13;
    const char* hello="hello network";for(unsigned i=0;i<request.length;++i)request.data[i]=hello[i];
    check(net(NET_TCP,&request,sizeof(request))==0,40);check(wait_result()==6,41);
    long length=net(NET_READ,response,sizeof(response));check(length==17,42);
    const char* expected="WYZAR-NETWORK-OK\n";for(unsigned i=0;i<17;++i)check(response[i]==expected[i],43);
    check(net(NET_CANCEL,0,0)==0,44);
    check(net(NET_RUNTIME_GET,&runtime_info,sizeof(runtime_info))==0&&runtime_info.interrupt_mode!=NET_IRQ_POLL&&runtime_info.interrupts>0,73);
    uint64_t recovered=runtime_info.recoveries;
    check(net(NET_RESET,&info,0)==-1,74);check(net(NET_RESET,0,1)==-1,75);check(net(NET_RESET,0,0)==0,76);
    for(unsigned i=0;i<500;++i){check(net(NET_RUNTIME_GET,&runtime_info,sizeof(runtime_info))==0,77);
        if(runtime_info.recoveries>recovered)break;pause_ms(20);}
    check(runtime_info.recoveries==recovered+1&&!runtime_info.recovery_failures&&!runtime_info.flags,78);
    check(net(NET_INFO,&info,sizeof(info))==0&&info.link&&info.address==0x0a00020f,79);
    check(net(NET_PING,&request,sizeof(request))==0&&wait_result()==6&&net(NET_CANCEL,0,0)==0,80);
    finish(0x600d);
}
