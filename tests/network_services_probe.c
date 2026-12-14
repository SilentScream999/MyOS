#include <stdint.h>
#include "src/core/network_abi.h"
volatile uint32_t network_services_result=1,network_services_stage=1;
static NetworkInfo info;
static NetworkDetails details;
static NetworkRequest request;
static NetworkDatagram datagram;
static unsigned char response[NET_RESPONSE_MAX];
static long call(uint64_t n,uint64_t a,uint64_t b,uint64_t c){long r;__asm__ volatile("syscall":"=a"(r):"a"(n),"D"(a),"S"(b),"d"(c):"rcx","r11","memory");return r;}
static long net(unsigned action,void* p,unsigned bytes){return call(SYS_NETWORK,action,(uint64_t)p,bytes);}
static void pause_ms(unsigned ms){call(35,ms,0,0);}
static void finish(unsigned code){network_services_result=code;for(;;)pause_ms(100);}
static void check(int condition,unsigned code){if(!condition)finish(code);}
static void status(void){check(net(NET_INFO,&info,sizeof(info))==0,10);check(net(NET_DETAILS,&details,sizeof(details))==0,11);}
static unsigned wait_response(void){for(unsigned i=0;i<500;++i){status();if(info.state==6||info.state==7)return info.state;pause_ms(20);}finish(12);return 0;}
static void lookup(const char* name,int success,unsigned error){
    request.length=0;while(name[request.length]){request.data[request.length]=name[request.length];++request.length;}
    check(net(NET_RESOLVE,&request,sizeof(request))==0,50);
    unsigned state=wait_response();check(success?state==6:state==7&&info.error==error,51);
    if(success){check(net(NET_READ,response,sizeof(response))==4,52);check(response[0]==10&&response[1]==42&&response[2]==0&&response[3]==1,53);}
    check(net(NET_CANCEL,0,0)==0,54);
}
static int receive_udp(void){for(unsigned i=0;i<200;++i){long result=net(NET_UDP_RECV,&datagram,sizeof(datagram));check(result>=0,30);if(result==1)return 1;pause_ms(10);}return 0;}
void _start(void){
    for(unsigned i=0;i<1000;++i){status();if(info.address&&details.dhcp_state==4)break;pause_ms(20);}
    check(details.automatic&&info.address==0x0a2a000f&&info.mask==0xffffff00&&info.gateway==0x0a2a0001&&details.dns_server==0x0a2a0035,13);
    check(details.lease_seconds>0&&details.lease_seconds<=6,14);network_services_stage=2;
    check(net(NET_UDP_OPEN,&datagram,sizeof(datagram))==0,20);uint32_t handle=datagram.handle;
    datagram.address=0x0a2a0001;datagram.port=18081;datagram.length=5;const char* hello="hello";
    for(unsigned i=0;i<5;++i)datagram.data[i]=hello[i];
    check(net(NET_UDP_SEND,&datagram,sizeof(datagram))==0,21);check(receive_udp(),22);
    check(datagram.address==0x0a2a0001&&datagram.port==18081&&datagram.length==9,23);
    const char* expected="udp:hello";for(unsigned i=0;i<9;++i)check(datagram.data[i]==expected[i],24);
    datagram.length=0;check(net(NET_UDP_SEND,&datagram,sizeof(datagram))==0,25);check(receive_udp()&&datagram.length==0,26);
    datagram.length=5;const char* flood="flood";for(unsigned i=0;i<5;++i)datagram.data[i]=flood[i];
    check(net(NET_UDP_SEND,&datagram,sizeof(datagram))==0,27);pause_ms(300);
    unsigned queued=0;while(net(NET_UDP_RECV,&datagram,sizeof(datagram))==1)++queued;
    check(queued==4,28);status();check(details.udp_dropped>=2,29);
    datagram.handle=handle+1;check(net(NET_UDP_RECV,&datagram,sizeof(datagram))==-2,31);
    datagram.handle=handle;check(net(NET_UDP_CLOSE,&datagram,sizeof(datagram))==0,32);
    check(net(NET_UDP_RECV,&datagram,sizeof(datagram))==-2,33);network_services_stage=3;
    lookup("HOST.test.",1,0);status();uint32_t queries=details.dns_queries,hits=details.dns_cache_hits;
    lookup("host.test",1,0);status();check(details.dns_queries==queries&&details.dns_cache_hits==hits+1,55);
    lookup("alias.test",1,0);lookup("missing.test",0,9);lookup("truncated.test",0,11);
    pause_ms(2200);status();queries=details.dns_queries;lookup("host.test",1,0);status();check(details.dns_queries>queries,56);
    network_services_stage=4;
    // The independent fixture ACKs one renewal and one rebind, then lets a
    // lease expire. A new DISCOVER assigns a different address.
    for(unsigned i=0;i<2000;++i){status();if(info.address==0x0a2a0010&&details.dhcp_state==4)break;pause_ms(20);}
    check(info.address==0x0a2a0010&&details.automatic&&details.dns_server==0x0a2a0035,60);
    queries=details.dns_queries;lookup("host.test",1,0);status();check(details.dns_queries>queries,61);
    network_services_stage=5;finish(0x601d);
}
