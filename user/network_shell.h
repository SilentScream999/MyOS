#ifndef WYZAR_NETWORK_SHELL_H
#define WYZAR_NETWORK_SHELL_H
#include "src/core/network_abi.h"
#include "network_devices.h"
#include "wifi_networks.h"
static int64_t network_call(uint64_t action,void* buffer,uint64_t bytes){
    int64_t result;__asm__ volatile("syscall":"=a"(result):"a"((uint64_t)SYS_NETWORK),"D"(action),"S"(buffer),"d"(bytes):"rcx","r11","memory");return result;
}
static int net_equal(const char* a,const char* b){while(*a&&*a==*b){++a;++b;}return *a==*b;}
static char* net_word(char** cursor){char* p=*cursor;while(*p==' ')++p;if(!*p){*cursor=p;return 0;}char* start=p;while(*p&&*p!=' ')++p;if(*p)*p++=0;*cursor=p;return start;}
static int net_decimal(const char* p,unsigned limit,unsigned* out){
    if(!p||!*p)return 0;unsigned value=0;while(*p){if(*p<'0'||*p>'9'||value>(limit-(unsigned)(*p-'0'))/10)return 0;value=value*10+(*p++-'0');}*out=value;return 1;
}
static int net_ip(const char* p,uint32_t* ip){
    uint32_t value=0;if(!p)return 0;
    for(unsigned part=0;part<4;++part){unsigned n=0,digits=0;
        while(*p>='0'&&*p<='9'){if(++digits>3)return 0;n=n*10+(*p++-'0');if(n>255)return 0;}
        if(!digits||(part<3?*p++!='.':*p!=0))return 0;value=(value<<8)|n;
    }*ip=value;return 1;
}
static void net_print_ip(uint32_t ip){for(int shift=24;shift>=0;shift-=8){print_dec((ip>>shift)&255);if(shift)print(".");}}
static void net_zero(void* output,unsigned bytes){for(unsigned i=0;i<bytes;++i)((volatile unsigned char*)output)[i]=0;}
static void net_error(unsigned error){
    const char* messages[]={"none","timeout","ARP resolution failed","connection reset","response exceeds 4096 bytes","link lost","transmit failed",
        "network configuration changed","no DNS server configured","name has no IPv4 answer","DNS server error","DNS reply requires TCP fallback"};
    print("Network error: ");print(error<12?messages[error]:"unknown");print("\n");
}
static int net_lookup(const char* name,uint32_t* address){
    unsigned length=(unsigned)strlen(name);if(!length||length>253){print("Invalid hostname.\n");return 0;}
    NetworkRequest query;net_zero(&query,sizeof(query));query.length=(uint16_t)length;
    for(unsigned i=0;i<length;++i)query.data[i]=name[i];
    int64_t result=network_call(NET_RESOLVE,&query,sizeof(query));
    if(result<0){print(result==-2?"Network request busy.\n":"DNS request rejected; check link and addressing.\n");return 0;}
    for(unsigned wait=0;wait<500;++wait){NetworkInfo info;
        if(network_call(NET_INFO,&info,sizeof(info))<0)break;
        if(info.state==6||info.state==7){
            unsigned char bytes[4];int ok=info.state==6&&network_call(NET_READ,bytes,sizeof(bytes))==4;
            if(ok)*address=((uint32_t)bytes[0]<<24)|((uint32_t)bytes[1]<<16)|((uint32_t)bytes[2]<<8)|bytes[3];
            else net_error(info.error);network_call(NET_CANCEL,0,0);return ok;
        }sys_sleep(20);
    }network_call(NET_CANCEL,0,0);print("DNS lookup timed out.\n");return 0;
}
static void net_udp_command(char* cursor){
    char* target=net_word(&cursor);uint32_t address;unsigned port;
    if(!target||!net_decimal(net_word(&cursor),65535,&port)||!port){print("net udp <host> <port> <text>\n");return;}
    while(*cursor==' ')++cursor;unsigned length=(unsigned)strlen(cursor);
    if(!length||length>NET_UDP_MAX){print("UDP payload is empty or too long.\n");return;}
    if(!net_ip(target,&address)&&!net_lookup(target,&address))return;
    static NetworkDatagram message;net_zero(&message,sizeof(message));
    if(network_call(NET_UDP_OPEN,&message,sizeof(message))<0){print("No UDP endpoint available.\n");return;}
    uint32_t handle=message.handle;message.address=address;message.port=(uint16_t)port;message.length=(uint16_t)length;
    for(unsigned i=0;i<length;++i)message.data[i]=(unsigned char)cursor[i];
    if(network_call(NET_UDP_SEND,&message,sizeof(message))<0)print("UDP send rejected.\n");
    else for(unsigned wait=0;wait<250;++wait){message.handle=handle;message.reserved=0;int64_t result=network_call(NET_UDP_RECV,&message,sizeof(message));
        if(result<0)break;
        if(result==1&&message.address==address&&message.port==port){
            print("UDP received ");print_dec(message.length);print(" bytes:\n");
            for(unsigned i=0;i<message.length;++i)if(message.data[i]!='\n'&&message.data[i]!='\r'&&message.data[i]!='\t'&&(message.data[i]<32||message.data[i]==127))message.data[i]='?';
            sys_write(1,(const char*)message.data,message.length);print("\n");goto close_udp;
        }sys_sleep(20);if(wait==249)print("No UDP reply received.\n");
    }
close_udp:
    message.handle=handle;message.reserved=0;network_call(NET_UDP_CLOSE,&message,sizeof(message));
}
static int net_append(NetworkRequest* request,const char* text){
    while(*text){if(request->length==sizeof(request->data))return 0;request->data[request->length++]=*text++;}return 1;
}
static int64_t net_device_read(NetworkDeviceQuery* query){return network_call(NET_DEVICE_GET,query,sizeof(*query));}
static void net_devices_command(char* cursor){
    char* path=net_word(&cursor);if(net_word(&cursor)){print("net devices [report path]\n");return;}
    static char report[NET_DEVICE_REPORT_CAPACITY];int bytes=net_device_report(report,sizeof(report),net_device_read);
    NetworkAdapterInfo adapter;net_zero(&adapter,sizeof(adapter));adapter.version=NET_ADAPTER_VERSION;
    if(bytes>=0&&network_call(NET_ADAPTER_GET,&adapter,sizeof(adapter))==0)bytes=net_device_adapter_append(report,sizeof(report),(unsigned)bytes,&adapter);
    NetworkRuntimeInfo runtime;net_zero(&runtime,sizeof(runtime));runtime.version=NET_RUNTIME_VERSION;
    if(bytes>=0&&network_call(NET_RUNTIME_GET,&runtime,sizeof(runtime))==0)bytes=net_device_runtime_append(report,sizeof(report),(unsigned)bytes,&runtime);
    if(bytes<0){print(bytes==-2?"Network inventory report exceeded its buffer.\n":"Network inventory unavailable.\n");return;}
    sys_write(1,report,(uint64_t)bytes);
    if(path)print(sys_replace(path,report,(uint64_t)bytes)==0?"Inventory report saved.\n":"Could not save the inventory report.\n");
}
static unsigned net_wifi_choice_map[32],net_wifi_choice_count,net_wifi_choice_generation;
static void net_wifi_networks(void){
    net_wifi_choice_count=net_wifi_choice_generation=0;
    NetworkWifiScanQuery query;net_zero(&query,sizeof(query));query.version=NET_WIFI_SCAN_VERSION;
    int64_t status=network_call(NET_WIFI_SCAN_GET,&query,sizeof(query));
    if(status<0){print(status==-2?"Scan results are busy or belong to another process.\n":"No scan results for this terminal. Run net wifi scan CA on a fresh boot.\n");return;}
    if(query.state==NET_WIFI_SCAN_FAILED){print("Passive scan failed; run net wifi for stage details.\n");return;}
    if(!query.count){print("No networks found in the supported passive channel subset.\n");return;}
    print("Private passive results (this terminal only):\n");
    static NetworkWifiScanEntry rows[32];net_zero(rows,sizeof(rows));WifiNetworkGroup groups[32];
    for(unsigned i=0;i<query.count&&i<32;++i){
        if(i){query.index=i;if(network_call(NET_WIFI_SCAN_GET,&query,sizeof(query))<0){net_zero(rows,sizeof(rows));print("Scan results changed or became unavailable.\n");return;}}
        rows[i]=query.entry;
    }
    unsigned count=wifi_network_groups(rows,query.count,groups,32);
    net_wifi_choice_count=count;net_wifi_choice_generation=query.generation;
    for(unsigned i=0;i<count;++i)net_wifi_choice_map[i]=groups[i].connection_candidate;
    for(unsigned i=0;i<count;++i){query.entry=rows[wifi_display_index(&groups[i])];
        print_dec(i+1);print(". ");
        if(query.entry.flags&NET_WIFI_BSS_HIDDEN)print("[hidden]");
        else{char label[129];unsigned used=0;const char* hex="0123456789abcdef";
            for(unsigned j=0;j<query.entry.ssid_length&&j<32;++j){unsigned c=query.entry.ssid[j];
                if(c>=32&&c<127&&c!='\\')label[used++]=c;
                else{label[used++]='\\';label[used++]='x';label[used++]=hex[c>>4];label[used++]=hex[c&15];}}
            label[used]=0;print(label);
        }
        print("  channel ");print_dec(query.entry.channel);if(wifi_indoor_only(query.entry.channel))print(" (indoor only)");print("  ");
        int64_t signal=query.entry.signal_dbm;if(signal<0){print("-");signal=-signal;}print_dec((uint64_t)signal);print(" dBm  ");
        print(query.entry.security==NET_WIFI_SECURITY_WPA2_CCMP?"WPA2-Personal AES/CCMP":
            query.entry.security==NET_WIFI_SECURITY_OPEN?"open (unsupported)":
            query.entry.security==NET_WIFI_SECURITY_MFP_REQUIRED?"required management protection (unsupported)":
            query.entry.security==NET_WIFI_SECURITY_LEGACY?"legacy security (unsupported)":"other RSN security (unsupported)");
        if(groups[i].members>1){print("  (");print_dec(groups[i].members);print(" access points)");}print("\n");
        if(groups[i].connection_candidate!=UINT32_MAX)print("   Permitted candidate for the association trial.\n");
    }
    net_zero(rows,sizeof(rows));net_zero(&query,sizeof(query));
}
static void net_help(void){
    print("net wifi\nnet wifi firmware\nnet wifi nvm\nnet wifi runtime CA\nnet wifi scan CA\nnet wifi survey CA\nnet wifi associate CA\nnet wifi networks\nnet wifi choose <number>\nnet wifi stop  (same terminal; one Wi-Fi job per boot)\n");
    print("net status\nnet devices [report path]\nnet reset\nnet dhcp\nnet config <IPv4> <mask> <gateway|0.0.0.0> [DNS]\nnet dns <server IPv4>\nnet resolve <hostname>\nnet ping <host>\nnet tcp <host> <port> <text>\nnet get <host> <port> </path>\nnet udp <host> <port> <text>\nnet cancel\n");
}
static void net_command(const char* input){
    char command[512];unsigned count=0;while(input[count]&&count+1<sizeof(command)){command[count]=input[count];++count;}command[count]=0;
    if(input[count]){print("Network command is too long.\n");return;}
    char* cursor=command;char* verb=net_word(&cursor);NetworkInfo info;NetworkRequest request;
    net_zero(&request,sizeof(request));
    if(verb&&net_equal(verb,"devices")){net_devices_command(cursor);return;}
    if(verb&&net_equal(verb,"wifi")){
        char* option=net_word(&cursor);
        if(option){
            if(net_equal(option,"stop")){
                if(net_word(&cursor)){print("net wifi stop\n");return;}
                int64_t status=network_call(NET_WIFI_STOP,0,0);print(status==0?"Association trial cancellation queued.\n":status==-2?"The trial belongs to another process.\n":"No active association trial.\n");return;
            }
            if(net_equal(option,"choose")){
                unsigned number=0;
                if(!net_decimal(net_word(&cursor),32,&number)||!number||net_word(&cursor)){print("net wifi choose <number>\n");return;}
                if(!net_wifi_choice_count||number>net_wifi_choice_count){print("Run net wifi networks in this terminal first.\n");return;}
                if(net_wifi_choice_map[number-1]==UINT32_MAX){print("This group has no permitted WPA2 candidate for the initial trial.\n");return;}
                NetworkWifiSelection request;net_zero(&request,sizeof(request));request.version=1;request.index=net_wifi_choice_map[number-1];request.generation=net_wifi_choice_generation;
                int64_t status=network_call(NET_WIFI_CHOOSE,&request,sizeof(request));
                print(status==0?"Association target selected. Wait a few seconds, then run net wifi.\n":status==-6?"Results changed; run net wifi networks again.\n":status==-2?"Selection is unavailable or already in progress.\n":"No active compatible trial. On a fresh boot, run net wifi associate CA first.\n");return;
            }
            if(net_equal(option,"networks")){
                if(net_word(&cursor)){print("net wifi networks\n");return;}net_wifi_networks();return;
            }
            if(net_equal(option,"runtime")||net_equal(option,"scan")||net_equal(option,"survey")||net_equal(option,"associate")){
                int association=net_equal(option,"associate"),survey=net_equal(option,"survey"),scan=association||survey||net_equal(option,"scan");
                char* country=net_word(&cursor);
                if(!country||!net_equal(country,"CA")||net_word(&cursor)){print("net wifi runtime CA\nnet wifi scan CA\nnet wifi survey CA\nnet wifi associate CA\n");return;}
                NetworkWifiRuntimeRequest request;net_zero(&request,sizeof(request));request.version=NET_WIFI_RUNTIME_VERSION;
                request.country[0]='C';request.country[1]='A';
                int64_t status=network_call(association?NET_WIFI_ASSOCIATE:survey?NET_WIFI_SURVEY:scan?NET_WIFI_SCAN:NET_WIFI_RUNTIME,&request,sizeof(request));
                print(status==0?(association?"Association trial queued. Wait about 15 seconds, then use net wifi networks and net wifi choose <number> in this terminal. Selection expires after 60 seconds.\n":survey?"Passive survey queued. Wait about 15 seconds; then use net wifi and net wifi networks in this terminal.\n":scan?"Passive scan queued. Wait several seconds; use net wifi for metadata or net wifi networks in this terminal for private results.\n":"Wi-Fi runtime checkpoint queued. Wait several seconds, then run net wifi.\n"):
                    status==-2?"Wi-Fi test is busy, sleeping or already attempted; reboot before retrying.\n":
                    status==-5?"Bundled operational Wi-Fi firmware did not validate.\n":"No verified Intel 8265 is available for the runtime test.\n");return;
            }
            if((!net_equal(option,"firmware")&&!net_equal(option,"nvm"))||net_word(&cursor)){print("net wifi [firmware|nvm|runtime CA|scan CA|survey CA|associate CA|networks|choose <number>|stop]\n");return;}
            int64_t status=network_call(net_equal(option,"nvm")?NET_WIFI_NVM:NET_WIFI_FIRMWARE,0,0);
            print(status==0?"Wi-Fi checkpoint queued. Wait a few seconds, then run net wifi.\n":
                status==-2?"Wi-Fi test is busy, sleeping or already attempted; reboot before retrying.\n":
                status==-5?"Bundled Wi-Fi firmware did not validate.\n":"No verified Intel 8265 is available for the firmware test.\n");return;
        }
        int64_t fd=(int64_t)sys_open("/run/wifi.txt",0);
        if(fd<0){print("Wi-Fi probe report is unavailable.\n");return;}
        char text[256];unsigned total=0;
        while(total<NET_WIFI_REPORT_CAPACITY){uint64_t bytes=sys_read((uint64_t)fd,text,sizeof(text));
            if(bytes>sizeof(text)){print("Could not read the Wi-Fi probe report.\n");break;}
            if(!bytes)break;sys_write(1,text,bytes);total+=(unsigned)bytes;}
        sys_close((uint64_t)fd);return;
    }
    if(verb&&net_equal(verb,"reset")){
        if(net_word(&cursor)){print("net reset\n");return;}
        int64_t result=network_call(NET_RESET,0,0);
        print(result==0?"Network reset queued; existing connections will close.\n":result==-2?"Network reset is busy.\n":"No network adapter is available to reset.\n");return;
    }
    if(!verb||net_equal(verb,"status")){
        if(network_call(NET_INFO,&info,sizeof(info))<0){print("Network status unavailable.\n");return;}
        NetworkAdapterInfo adapter;net_zero(&adapter,sizeof(adapter));adapter.version=NET_ADAPTER_VERSION;
        int detailed=network_call(NET_ADAPTER_GET,&adapter,sizeof(adapter))==0;
        if(detailed&&adapter.backend==NET_BACKEND_RTL8168){
            print("RTL8168: XID ");char xid[4];const char* digits="0123456789abcdef";
            xid[0]=digits[(adapter.xid>>8)&15];xid[1]=digits[(adapter.xid>>4)&15];xid[2]=digits[adapter.xid&15];xid[3]=0;print(xid);
            print("; ");print(net_adapter_state(adapter.state));
            if(adapter.error){print("; ");print(net_adapter_error(adapter.error));}print("\n");
        }
        if(!info.available){print("No supported network adapter is ready. Use net devices for inventory.\n");return;}
        NetworkRuntimeInfo runtime;net_zero(&runtime,sizeof(runtime));runtime.version=NET_RUNTIME_VERSION;
        if(network_call(NET_RUNTIME_GET,&runtime,sizeof(runtime))==0){
            print("Service: ");print(net_interrupt_name(runtime.interrupt_mode));print("; interrupts ");print_dec(runtime.interrupts);
            print("; recoveries ");print_dec(runtime.recoveries);print("\n");
        }
        print(detailed&&adapter.backend==NET_BACKEND_IWL8265?"Intel 8265 Wi-Fi: ":detailed&&adapter.backend==NET_BACKEND_RTL8168?"RTL8168GU: ":"RTL8139: ");print(info.link?"link up\n":"link down\n");
        if(detailed&&info.link&&adapter.speed_mbps){print("Speed ");print_dec(adapter.speed_mbps);print(" Mbps\n");}print("MAC ");
        const char* hex="0123456789abcdef";for(unsigned i=0;i<6;++i){char pair[3]={hex[info.mac[i]>>4],hex[info.mac[i]&15],0};print(pair);if(i<5)print(":");}
        print("\nIPv4 ");net_print_ip(info.address);print(" mask ");net_print_ip(info.mask);print(" gateway ");net_print_ip(info.gateway);
        NetworkDetails details;if(network_call(NET_DETAILS,&details,sizeof(details))==0){
            const char* states[]={"disabled","discovering","requesting","checking address","bound","renewing","rebinding","retry backoff","waiting for link"};
            print("\nMode: ");print(details.automatic?"DHCP":"static");print("; DHCP ");print(details.dhcp_state<9?states[details.dhcp_state]:"unknown");
            print("\nDNS ");net_print_ip(details.dns_server);
            if(details.automatic&&details.lease_seconds){print("; lease remaining ");print_dec(details.lease_seconds);print(" seconds");}
            print("\nDNS queries ");print_dec(details.dns_queries);print(" cache hits ");print_dec(details.dns_cache_hits);
        }
        print("\nRX ");print_dec(info.rx_packets);print(" TX ");print_dec(info.tx_packets);print(" dropped ");print_dec(info.dropped);print("\n");return;
    }
    if(net_equal(verb,"cancel")){print(network_call(NET_CANCEL,0,0)<0?"Another process owns the network request.\n":"Network request cancelled.\n");return;}
    unsigned action;
    if(net_equal(verb,"dhcp")){
        if(net_word(&cursor)){net_help();return;}
        if(network_call(NET_DHCP,0,0)<0){print("DHCP request rejected; check adapter and pending requests.\n");return;}
        print("Requesting DHCP configuration...\n");
        for(unsigned wait=0;wait<1000;++wait){NetworkDetails details;
            if(network_call(NET_DETAILS,&details,sizeof(details))<0||network_call(NET_INFO,&info,sizeof(info))<0)break;
            if(info.address&&(details.dhcp_state==4||details.dhcp_state==5||details.dhcp_state==6)){
                print("DHCP address ");net_print_ip(info.address);print(" DNS ");net_print_ip(details.dns_server);print("\n");return;
            }
            if(details.dhcp_state==7||details.dhcp_state==8){print("DHCP is waiting for a server or link; background retries remain enabled.\n");return;}
            sys_sleep(20);
        }print("No lease yet; DHCP will continue retrying in the background.\n");return;
    }
    if(net_equal(verb,"dns")||net_equal(verb,"resolve")){
        char* value=net_word(&cursor);if(!value||net_word(&cursor)){net_help();return;}
        if(net_equal(verb,"dns")){
            if(!net_ip(value,&request.destination)){net_help();return;}
            print(network_call(NET_DNS_SERVER,&request,sizeof(request))<0?"DNS server rejected.\n":"DNS server applied (this boot).\n");
        }else {uint32_t address;if(net_lookup(value,&address)){print(value);print(" = ");net_print_ip(address);print("\n");}}
        return;
    }
    if(net_equal(verb,"udp")){net_udp_command(cursor);return;}
    if(net_equal(verb,"config")){
        if(!net_ip(net_word(&cursor),&request.address)||!net_ip(net_word(&cursor),&request.mask)||!net_ip(net_word(&cursor),&request.gateway)){net_help();return;}
        char* dns=net_word(&cursor);uint32_t dns_address=0;if((dns&&!net_ip(dns,&dns_address))||net_word(&cursor)){net_help();return;}
        if(network_call(NET_CONFIG,&request,sizeof(request))<0){print("Configuration rejected: check adapter, address, mask, gateway, and pending requests.\n");return;}
        if(dns){request.destination=dns_address;if(network_call(NET_DNS_SERVER,&request,sizeof(request))<0){print("IPv4 applied, but DNS server rejected.\n");return;}}
        print("Static network configuration applied (this boot).\n");return;
    }
    if(net_equal(verb,"ping"))action=NET_PING;
    else if(net_equal(verb,"tcp")||net_equal(verb,"get"))action=NET_TCP;
    else {net_help();return;}
    char* destination=net_word(&cursor);
    if(!destination){net_help();return;}
    if(!net_ip(destination,&request.destination)&&!net_lookup(destination,&request.destination))return;
    if(action==NET_TCP){
        unsigned port;if(!net_decimal(net_word(&cursor),65535,&port)||!port){net_help();return;}request.port=(uint16_t)port;
        while(*cursor==' ')++cursor;if(!*cursor){net_help();return;}
        if(net_equal(verb,"get")){
            if(*cursor!='/'||strlen(cursor)>128){net_help();return;}
            for(char* p=cursor;*p;++p)if((unsigned char)*p<=32||(unsigned char)*p>=127){net_help();return;}
            if(!net_append(&request,"GET ")||!net_append(&request,cursor)||!net_append(&request," HTTP/1.0\r\nHost: ")||
               !net_append(&request,destination)||!net_append(&request,"\r\nConnection: close\r\n\r\n")){print("Request is too long.\n");return;}
        }else if(!net_append(&request,cursor)){print("TCP request limit: 256 bytes.\n");return;}
    }else if(net_word(&cursor)){net_help();return;}
    int64_t result=network_call(action,&request,sizeof(request));
    if(result<0){print(result==-2?"Network request busy.\n":result==-3?"No supported network adapter.\n":result==-4?"Network link is down.\n":"Request rejected. Configure IPv4 and a route first.\n");return;}
    print(action==NET_PING?"Pinging...\n":"Connecting...\n");
    for(unsigned wait=0;wait<500;++wait){
        if(network_call(NET_INFO,&info,sizeof(info))<0)break;
        if(info.state==6||info.state==7){
            if(info.state==7)net_error(info.error);
            else if(action==NET_PING){print("Reply from ");net_print_ip(request.destination);print(" in ");print_dec(info.elapsed_ms);print(" ms\n");}
            else {static char response[NET_RESPONSE_MAX];int64_t n=network_call(NET_READ,response,sizeof(response));
                if(n>=0){print("TCP received ");print_dec((uint64_t)n);print(" bytes:\n");
                    // Remote terminal control bytes cannot alter local terminal state.
                    for(int64_t i=0;i<n;++i)if(response[i]!='\n'&&response[i]!='\r'&&response[i]!='\t'&&((unsigned char)response[i]<32||(unsigned char)response[i]==127))response[i]='?';
                    sys_write(1,response,(uint64_t)n);print("\n");}
            }
            network_call(NET_CANCEL,0,0);return;
        }sys_sleep(20);
    }network_call(NET_CANCEL,0,0);print("Network request timed out.\n");
}
#endif
