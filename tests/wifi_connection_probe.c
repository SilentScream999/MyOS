#include "user/native_socket.h"
#include "src/core/network_abi.h"
volatile uint32_t wifi_connection_result=1;
static NetworkProfile before,after;
static NetworkAdapterInfo adapter;
static NetworkInfo info;
static uint8_t data[512];
static long net(unsigned action,void* p,unsigned bytes){long r;__asm__ volatile("syscall":"=a"(r):"a"(SYS_NETWORK),"D"(action),"S"(p),"d"(bytes):"rcx","r11","memory");return r;}
static void pause_ms(unsigned ms){long r;__asm__ volatile("syscall":"=a"(r):"a"(35),"D"(ms):"rcx","r11","memory");}
static void finish(unsigned result){wifi_connection_result=result;for(;;)pause_ms(100);}
static void check(int ok,unsigned result){if(!ok)finish(result);}
void _start(void){
    check(net(NET_PROFILE_GET,&before,sizeof(before))==0,10);
    adapter.version=1;check(net(NET_ADAPTER_GET,&adapter,sizeof(adapter))==0&&adapter.backend==NET_BACKEND_IWL8265,11);
    long fd=native_socket_open(WSOCK_STREAM);check(fd>0,12);
    check(native_socket_connect(fd,0x0a2a0001,18080)==WSOCK_IN_PROGRESS,13);
    SocketPoll poll={(uint32_t)fd,WSOCK_OUT,0};check(native_socket_wait(&poll,1,20000)==1&&!(poll.revents&WSOCK_ERR),14);
    const char request[]="GET / HTTP/1.0\r\nHost: host.test\r\n\r\n";
    check(native_socket_send(fd,request,sizeof(request)-1)==sizeof(request)-1,15);
    unsigned received=0;int done=0;
    for(unsigned i=0;i<4000&&!done;++i){int n=native_socket_recv(fd,data+received,sizeof(data)-received);
        check(n>=0||n==WSOCK_AGAIN,16);if(n>0)received+=n;else if(!n)done=1;else pause_ms(10);check(received<sizeof(data),17);}
    check(done&&received>=5&&data[received-5]=='h'&&data[received-1]=='o',18);check(native_socket_close(fd)==0,19);
    fd=native_socket_open(WSOCK_DGRAM);check(fd>0,20);check(native_socket_connect(fd,0x0a2a0001,18081)==0,21);
    check(native_socket_send(fd,"wifi",4)==4,22);poll=(SocketPoll){(uint32_t)fd,WSOCK_IN,0};
    check(native_socket_wait(&poll,1,20000)==1,23);check(native_socket_recv(fd,data,sizeof(data))==8&&data[0]=='u'&&data[7]=='i',24);
    pause_ms(100);check(native_socket_recv(fd,data,sizeof(data))==WSOCK_AGAIN,30);check(native_socket_close(fd)==0,25);
    NetworkInterfaceRequest select={1,NET_INTERFACE_ETHERNET,{0,0}};check(net(NET_INTERFACE_SELECT,&select,sizeof(select))==0,26);
    check(net(NET_PROFILE_GET,&after,sizeof(after))==0,27);
    for(unsigned i=0;i<sizeof(before);++i)check(((uint8_t*)&before)[i]==((uint8_t*)&after)[i],28);
    for(unsigned i=0;i<500;++i){net(NET_INFO,&info,sizeof(info));if(info.address==0x0a00020f)break;pause_ms(10);}
    check(info.address==0x0a00020f,29);finish(0x6040);
}
