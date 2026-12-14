#ifndef WYZAR_NETWORK_SHELL_H
#define WYZAR_NETWORK_SHELL_H
#include "src/core/network_abi.h"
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
static int net_append(NetworkRequest* request,const char* text){
    while(*text){if(request->length==sizeof(request->data))return 0;request->data[request->length++]=*text++;}return 1;
}
static void net_help(void){
    print("net status\nnet config <IPv4> <mask> <gateway|0.0.0.0>\nnet ping <IPv4>\nnet tcp <IPv4> <port> <text>\nnet get <IPv4> <port> </path>\nnet cancel\n");
}
static void net_command(const char* input){
    char command[512];unsigned count=0;while(input[count]&&count+1<sizeof(command)){command[count]=input[count];++count;}command[count]=0;
    if(input[count]){print("Network command is too long.\n");return;}
    char* cursor=command;char* verb=net_word(&cursor);NetworkInfo info;NetworkRequest request;
    for(unsigned i=0;i<sizeof(request);++i)((volatile unsigned char*)&request)[i]=0;
    if(!verb||net_equal(verb,"status")){
        if(network_call(NET_INFO,&info,sizeof(info))<0){print("Network status unavailable.\n");return;}
        if(!info.available){print("No supported network adapter (first driver: RTL8139).\n");return;}
        print("RTL8139: ");print(info.link?"link up\n":"link down\n");print("MAC ");
        const char* hex="0123456789abcdef";for(unsigned i=0;i<6;++i){char pair[3]={hex[info.mac[i]>>4],hex[info.mac[i]&15],0};print(pair);if(i<5)print(":");}
        print("\nIPv4 ");net_print_ip(info.address);print(" mask ");net_print_ip(info.mask);print(" gateway ");net_print_ip(info.gateway);
        print("\nRX ");print_dec(info.rx_packets);print(" TX ");print_dec(info.tx_packets);print(" dropped ");print_dec(info.dropped);print("\n");return;
    }
    if(net_equal(verb,"cancel")){print(network_call(NET_CANCEL,0,0)<0?"Another process owns the network request.\n":"Network request cancelled.\n");return;}
    unsigned action;
    if(net_equal(verb,"config")){
        if(!net_ip(net_word(&cursor),&request.address)||!net_ip(net_word(&cursor),&request.mask)||!net_ip(net_word(&cursor),&request.gateway)||net_word(&cursor)){net_help();return;}
        print(network_call(NET_CONFIG,&request,sizeof(request))<0?"Configuration rejected: check adapter, address, mask, gateway, and pending requests.\n":"Network configuration applied (this boot).\n");return;
    }
    if(net_equal(verb,"ping"))action=NET_PING;
    else if(net_equal(verb,"tcp")||net_equal(verb,"get"))action=NET_TCP;
    else {net_help();return;}
    char* destination=net_word(&cursor);
    if(!net_ip(destination,&request.destination)){net_help();return;}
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
            if(info.state==7){const char* errors[]={"none","timeout","ARP resolution failed","connection reset","response exceeds 4096 bytes","link lost","transmit failed"};
                print("Network error: ");print(info.error<7?errors[info.error]:"unknown");print("\n");}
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
