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
static int contains(const char* bytes,unsigned length,const char* text){
    for(unsigned i=0;i<length;++i){unsigned j=0;while(text[j]&&i+j<length&&bytes[i+j]==text[j])++j;if(!text[j])return 1;}return 0;
}
static void check_wifi_report(void){
    check(net(NET_WIFI_FIRMWARE,(void*)1,0)==-1,97);
    check(net(NET_WIFI_FIRMWARE,0,1)==-1,98);
    check(net(NET_WIFI_FIRMWARE,0,0)==-3,99);
    check(net(NET_WIFI_NVM,(void*)1,0)==-1,100);
    check(net(NET_WIFI_NVM,0,1)==-1,101);
    check(net(NET_WIFI_NVM,0,0)==-3,102);
    NetworkWifiRuntimeRequest runtime={NET_WIFI_RUNTIME_VERSION,{'C','A'},{0,0}};
    check(net(NET_WIFI_RUNTIME,0,0)==-1,103);
    check(net(NET_WIFI_RUNTIME,(void*)1,sizeof(runtime))==-1,104);
    check(net(NET_WIFI_RUNTIME,&runtime,sizeof(runtime)-1)==-1,105);
    runtime.reserved[0]=1;check(net(NET_WIFI_RUNTIME,&runtime,sizeof(runtime))==-1,106);runtime.reserved[0]=0;
    runtime.country[0]='X';check(net(NET_WIFI_RUNTIME,&runtime,sizeof(runtime))==-1,107);runtime.country[0]='C';
    runtime.version=0;check(net(NET_WIFI_RUNTIME,&runtime,sizeof(runtime))==-1,109);runtime.version=NET_WIFI_RUNTIME_VERSION;
    check(net(NET_WIFI_RUNTIME,&runtime,sizeof(runtime))==-3,108);
    check(net(NET_WIFI_SCAN,0,0)==-1,110);
    check(net(NET_WIFI_SCAN,(void*)1,sizeof(runtime))==-1,111);
    runtime.reserved[1]=1;check(net(NET_WIFI_SCAN,&runtime,sizeof(runtime))==-1,112);runtime.reserved[1]=0;
    check(net(NET_WIFI_SCAN,&runtime,sizeof(runtime))==-3,113);
    NetworkWifiScanQuery scan={0};scan.version=NET_WIFI_SCAN_VERSION;
    check(net(NET_WIFI_SCAN_GET,(void*)1,sizeof(scan))==-1,114);
    check(net(NET_WIFI_SCAN_GET,&scan,sizeof(scan)-1)==-1,115);
    scan.reserved=1;check(net(NET_WIFI_SCAN_GET,&scan,sizeof(scan))==-1,116);scan.reserved=0;
    scan.version=0;check(net(NET_WIFI_SCAN_GET,&scan,sizeof(scan))==-1,117);scan.version=NET_WIFI_SCAN_VERSION;
    check(net(NET_WIFI_SCAN_GET,&scan,sizeof(scan))==-3,118);
    check(net(NET_WIFI_SURVEY,0,0)==-1,119);
    check(net(NET_WIFI_SURVEY,(void*)1,sizeof(runtime))==-1,120);
    runtime.reserved[0]=1;check(net(NET_WIFI_SURVEY,&runtime,sizeof(runtime))==-1,121);runtime.reserved[0]=0;
    runtime.version=0;check(net(NET_WIFI_SURVEY,&runtime,sizeof(runtime))==-1,122);runtime.version=NET_WIFI_RUNTIME_VERSION;
    check(net(NET_WIFI_SURVEY,&runtime,sizeof(runtime))==-3,123);
    check(net(NET_WIFI_ASSOCIATE,0,0)==-1,124);
    check(net(NET_WIFI_ASSOCIATE,(void*)1,sizeof(runtime))==-1,125);
    check(net(NET_WIFI_ASSOCIATE,&runtime,sizeof(runtime))==-3,126);
    NetworkWifiSelection selection={1,0,0,0};
    check(net(NET_WIFI_CHOOSE,(void*)1,sizeof(selection))==-1,127);
    check(net(NET_WIFI_CHOOSE,&selection,sizeof(selection)-1)==-1,128);
    selection.version=0;check(net(NET_WIFI_CHOOSE,&selection,sizeof(selection))==-1,129);selection.version=1;
    selection.reserved=1;check(net(NET_WIFI_CHOOSE,&selection,sizeof(selection))==-1,130);selection.reserved=0;
    check(net(NET_WIFI_CHOOSE,&selection,sizeof(selection))==-3,131);
    NetworkWifiStart start={1,0,1,0,{0}};
    check(net(NET_WIFI_START_SERVICE,(void*)1,sizeof(start))==-1,201);
    check(net(NET_WIFI_START_SERVICE,&start,sizeof(start))==-3,202);
    check(net(NET_WIFI_STOP,(void*)1,0)==-1,132);
    check(net(NET_WIFI_STOP,0,1)==-1,133);
    check(net(NET_WIFI_STOP,0,0)==-3,134);
    check(net(NET_WIFI_HANDSHAKE,(void*)1,sizeof(runtime))==-1,135);
    check(net(NET_WIFI_HANDSHAKE,&runtime,sizeof(runtime))==-3,136);
    static NetworkWifiSessionInfo session;session.version=1;
    check(net(NET_WIFI_SESSION_GET,(void*)1,sizeof(session))==-1,137);
    session.reserved=1;check(net(NET_WIFI_SESSION_GET,&session,sizeof(session))==-1,138);session.reserved=0;
    check(net(NET_WIFI_SESSION_GET,&session,sizeof(session))==-3,139);
    static NetworkWifiEapol eapol;eapol.version=1;
    check(net(NET_WIFI_EAPOL_RECV,(void*)1,sizeof(eapol))==-1,140);
    check(net(NET_WIFI_EAPOL_RECV,&eapol,sizeof(eapol))==-3,141);
    check(net(NET_WIFI_EAPOL_SEND,&eapol,sizeof(eapol))==-1,142);
    check(net(NET_WIFI_HANDSHAKE_DONE,(void*)1,0)==-1,143);
    check(net(NET_WIFI_HANDSHAKE_DONE,0,0)==-3,144);
    check(net(NET_WIFI_NETWORK_TRIAL,0,0)==-1,145);
    check(net(NET_WIFI_NETWORK_TRIAL,(void*)1,sizeof(runtime))==-1,146);
    runtime.reserved[0]=1;check(net(NET_WIFI_NETWORK_TRIAL,&runtime,sizeof(runtime))==-1,147);runtime.reserved[0]=0;
    check(net(NET_WIFI_NETWORK_TRIAL,&runtime,sizeof(runtime))==-3,148);
    static NetworkWifiDataInfo data_info;data_info.version=1;
    check(net(NET_WIFI_DATA_INFO,(void*)1,sizeof(data_info))==-1,149);
    check(net(NET_WIFI_DATA_INFO,&data_info,sizeof(data_info)-1)==-1,150);
    data_info.reserved=1;check(net(NET_WIFI_DATA_INFO,&data_info,sizeof(data_info))==-1,151);data_info.reserved=0;
    data_info.version=0;check(net(NET_WIFI_DATA_INFO,&data_info,sizeof(data_info))==-1,152);data_info.version=1;
    check(net(NET_WIFI_DATA_INFO,&data_info,sizeof(data_info))==-3,153);
    static NetworkWifiData data;data.version=1;
    for(unsigned action=NET_WIFI_ETH_GET;action<=NET_WIFI_ETH_SEND;++action){
        check(net(action,(void*)1,sizeof(data))==-1,154);
        check(net(action,&data,sizeof(data)-1)==-1,155);
        data.version=0;check(net(action,&data,sizeof(data))==-1,156);data.version=1;
        data.reserved=1;check(net(action,&data,sizeof(data))==-1,157);data.reserved=0;
        check(net(action,&data,sizeof(data))==-3,158);
    }
    NetworkWifiConnectRequest connect_request={1,{'C','A'},{0,0},0,0};
    check(net(NET_WIFI_CONNECT,(void*)1,sizeof(connect_request))==-1,159);
    check(net(NET_WIFI_CONNECT,&connect_request,sizeof(runtime))==-1,168);
    check(net(NET_WIFI_CONNECT,&connect_request,sizeof(connect_request))==-3,160);
    connect_request.flags=NET_WIFI_CONNECT_AUTO;check(net(NET_WIFI_CONNECT,&connect_request,sizeof(connect_request))==-1,169);
    static NetworkWifiStatus wifi_status;wifi_status.version=1;
    check(net(NET_WIFI_STATUS,(void*)1,sizeof(wifi_status))==-1,161);
    wifi_status.reserved=1;check(net(NET_WIFI_STATUS,&wifi_status,sizeof(wifi_status))==-1,162);wifi_status.reserved=0;
    check(net(NET_WIFI_STATUS,&wifi_status,sizeof(wifi_status))==0&&!wifi_status.available&&!wifi_status.busy&&!wifi_status.selected,163);
    check(net(NET_WIFI_DISCONNECT,(void*)1,0)==-1,164);
    check(net(NET_WIFI_DISCONNECT,0,0)==-3,165);
    NetworkInterfaceRequest interface_request={1,NET_INTERFACE_WIFI,{0,0}};
    check(net(NET_INTERFACE_SELECT,(void*)1,sizeof(interface_request))==-1,166);
    check(net(NET_INTERFACE_SELECT,&interface_request,sizeof(interface_request))==-3,167);
    long fd=call(2,(uint64_t)"/run/wifi.txt",0,0);check(fd>=0,90);
    long length=call(0,(uint64_t)fd,(uint64_t)response,sizeof(response));check(length>0&&length<=2048,91);
    check(contains(response,(unsigned)length,"Wyzar Wi-Fi bring-up v1"),92);
    check(contains(response,(unsigned)length,"no Intel 8265 PCI candidate found"),93);
    check(contains(response,(unsigned)length,"Use Settings > Network > Wi-Fi"),94);
    check(call(0,(uint64_t)fd,(uint64_t)response,1)==0,95);call(3,(uint64_t)fd,0,0);
    fd=call(2,(uint64_t)"/run/wifi.txt",1,0);
    if(fd>=0){check(call(1,(uint64_t)fd,(uint64_t)"X",1)<=0,96);call(3,(uint64_t)fd,0,0);}
}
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
    check_inventory();check_wifi_report();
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
        check(wait_result()==6,32);check(net(NET_CANCEL,0,0)==0,33);
    }
    // Multiple RX/TX descriptor cycles; the large-stream test covers RX wrap.
    check(info.rx_packets>=160&&info.tx_packets>=160,34);
    request.port=TEST_TCP_PORT;request.length=13;
    const char* hello="hello network";for(unsigned i=0;i<request.length;++i)request.data[i]=hello[i];
    check(net(NET_TCP,&request,sizeof(request))==0,40);
    // The local TCP fixture withholds its reply, keeping this request pending.
    // An immediate ICMP reply can finish between two syscalls, so ping is not
    // a reliable fixture for asserting the busy return.
    check(net(NET_CONFIG,&request,sizeof(request))==-2,31);check(wait_result()==6,41);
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
