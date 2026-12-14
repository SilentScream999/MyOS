#include "user/native_socket.h"
#include "src/core/network_abi.h"
volatile uint32_t socket_probe_result=1,socket_probe_stage=0;
volatile uint32_t socket_probe_progress[6];
volatile int32_t socket_probe_error=0;
static uint8_t data[4096];
static NetworkRequest configuration;
static long call(uint64_t n,uint64_t a,uint64_t b,uint64_t c){long r;__asm__ volatile("syscall":"=a"(r):"a"(n),"D"(a),"S"(b),"d"(c):"rcx","r11","memory");return r;}
static void pause_ms(unsigned ms){call(35,ms,0,0);}
static void finish(unsigned code){socket_probe_result=code;for(;;)pause_ms(100);}
static void check(int ok,unsigned code){if(!ok)finish(code);}
static void wait_ready(uint32_t fd,unsigned events,unsigned code){SocketPoll p={fd,(uint16_t)events,0};
    check(native_socket_wait(&p,1,20000)==1,code);check(!(p.revents&(WSOCK_ERR|WSOCK_NVAL)),code+1);}
void _start(void){
    NetworkInfo network;
    check(call(SYS_NETWORK,NET_INFO,(uint64_t)&network,sizeof(network))==0,10);
    if(!network.available){check(native_socket_open(WSOCK_STREAM)==WSOCK_NET_DOWN,11);finish(0x601e);}
    for(unsigned i=0;!network.address&&i<1000;++i){pause_ms(20);call(SYS_NETWORK,NET_INFO,(uint64_t)&network,sizeof(network));}
    check(network.address==0x0a00020f,12);socket_probe_stage=1;
    // A config change must invalidate older transports before returning, so
    // sockets opened immediately afterwards are not failed by the next worker.
    configuration.address=network.address;configuration.mask=network.mask;configuration.gateway=network.gateway;
    check(call(SYS_NETWORK,NET_CONFIG,(uint64_t)&configuration,sizeof(configuration))==0,17);
    check(call(SYS_SOCKET,WSOCK_CREATE,0xffff800000000000ull,sizeof(SocketRequest))==WSOCK_FAULT,13);
    SocketRequest request=native_socket_request(0);request.type=WSOCK_STREAM;request.reserved1=1;
    check(native_socket_call(WSOCK_CREATE,&request)==WSOCK_INVALID,14);
    request=native_socket_request(0);request.count=WSOCK_POLL_MAX+1;
    check(native_socket_call(WSOCK_POLL,&request)==WSOCK_INVALID,15);
    request.count=1;request.buffer=0xffff800000000000ull;
    check(native_socket_call(WSOCK_POLL,&request)==WSOCK_FAULT,16);
    uint32_t clients[3];SocketPoll polls[3];SocketInfo info;
    for(unsigned i=0;i<3;++i){long fd=native_socket_open(WSOCK_STREAM);check(fd>0,20);clients[i]=(uint32_t)fd;
        check(native_socket_connect(clients[i],0x0a000202,TEST_TCP_PORT)==WSOCK_IN_PROGRESS,21);
        polls[i]=(SocketPoll){clients[i],WSOCK_OUT,0};}
    for(unsigned i=0;i<3;++i){wait_ready(clients[i],WSOCK_OUT,22);check(native_socket_info(clients[i],&info)==0&&info.state==TcEstablished,24);}
    request=native_socket_request(clients[0]);request.buffer=0xffff800000000000ull;request.length=4;
    check(native_socket_call(WSOCK_SEND,&request)==WSOCK_FAULT,25);
    request.buffer=(uint64_t)data;request.length=WSOCK_IO_MAX+1;check(native_socket_call(WSOCK_RECV,&request)==WSOCK_INVALID,26);
    unsigned sent[3]={0,0,0},received[3]={0,0,0};int shutdown[3]={0,0,0},eof[3]={0,0,0};unsigned blocked=0;
    const unsigned total=131117;socket_probe_stage=2;
    for(unsigned step=0;step<12000;++step){int done=1;
        for(unsigned i=0;i<3;++i){
            // Fill the send ring until backpressure is reported; partial writes
            // must preserve the exact byte offset on every independent stream.
            while(sent[i]<total){unsigned n=total-sent[i];if(n>sizeof(data))n=sizeof(data);
                for(unsigned j=0;j<n;++j)data[j]=(uint8_t)((sent[i]+j+i)%251);
                int result=native_socket_send(clients[i],data,n);
                if(result==WSOCK_AGAIN){++blocked;break;}check(result>0&&result<=(int)n,30);sent[i]+=(unsigned)result;
            }
            if(sent[i]==total&&!shutdown[i]){check(native_socket_shutdown(clients[i],1)==0,31);shutdown[i]=1;}
            if(!eof[i]){int n=native_socket_recv(clients[i],data,sizeof(data));if(n<0&&n!=WSOCK_AGAIN)socket_probe_error=n;check(n>=0||n==WSOCK_AGAIN,32);
                if(n>0){for(int j=0;j<n;++j)check(data[j]==(uint8_t)((received[i]+j+i+17)%251),33);received[i]+=(unsigned)n;}
                if(n==0){check(received[i]==total,34);eof[i]=1;}}
            socket_probe_progress[i]=sent[i];socket_probe_progress[i+3]=received[i];done&=eof[i];
        }
        if(done)break;pause_ms(10);
    }
    check(blocked>0,35);
    for(unsigned i=0;i<3;++i){check(sent[i]==total&&received[i]==total&&eof[i],36);check(native_socket_info(clients[i],&info)==0&&info.sent_bytes==total&&info.received_bytes==total,37);
        check(native_socket_close(clients[i])==0,38);check(native_socket_send(clients[i],data,1)==WSOCK_BAD_FD,39);}
    long listener=native_socket_open(WSOCK_STREAM);check(listener>0,40);check(native_socket_bind(listener,0,18082)==0,41);check(native_socket_listen(listener,4)==0,42);
    socket_probe_stage=3;
    wait_ready(listener,WSOCK_IN,43);uint32_t peer=0;uint16_t port=0;
    long accepted=native_socket_accept(listener,&peer,&port);check(accepted>0&&peer&&port,45);
    unsigned offset=0;int done=0;
    for(unsigned step=0;step<6000&&!done;++step){int n=native_socket_recv(accepted,data,sizeof(data));check(n>=0||n==WSOCK_AGAIN,46);
        if(n>0){for(int j=0;j<n;++j)check(data[j]==(uint8_t)((offset+j)%241),47);offset+=(unsigned)n;
            unsigned written=0;while(written<(unsigned)n){int count=native_socket_send(accepted,data+written,(unsigned)n-written);
                if(count==WSOCK_AGAIN){wait_ready(accepted,WSOCK_OUT,48);continue;}check(count>0,50);written+=(unsigned)count;}}
        if(n==0)done=1;if(n==WSOCK_AGAIN)pause_ms(10);
    }
    check(done&&offset==30007,51);check(native_socket_shutdown(accepted,1)==0,52);
    check(native_socket_close(accepted)==0&&native_socket_close(listener)==0,53);
    socket_probe_stage=4;long udp=native_socket_open(WSOCK_DGRAM);check(udp>0,60);
    check(native_socket_connect(udp,0x0a000202,TEST_UDP_PORT)==0,61);check(native_socket_send(udp,"datagram",8)==8,62);wait_ready(udp,WSOCK_IN,63);
    unsigned flags=0;check(native_socket_recvfrom(udp,data,4,&peer,&port,&flags)==4&&flags==WSOCK_TRUNC&&peer==0x0a000202&&port==TEST_UDP_PORT,65);
    check(data[0]=='d'&&data[3]=='a',66);check(native_socket_send(udp,0,0)==0,67);wait_ready(udp,WSOCK_IN,68);
    check(native_socket_recv(udp,data,sizeof(data))==0,70);check(native_socket_recv(udp,data,sizeof(data))==WSOCK_AGAIN,71);
    check(native_socket_shutdown(udp,2)==0&&native_socket_send(udp,data,1)==WSOCK_PIPE,72);check(native_socket_close(udp)==0,73);
    socket_probe_stage=5;finish(0x601d);
}
